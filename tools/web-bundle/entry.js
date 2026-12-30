import { x25519 } from "@noble/curves/ed25519.js";
import { ctr } from "@noble/ciphers/aes.js"
import { encodeSessionCmd0, encodeSessionCmd1 } from "./sec1"
import { CMD_SCAN_WIFI_START, CMD_SCAN_WIFI_STATUS, encodeCmdScanWifiResult } from "./network_scan"
import { asBytes, asInt, asInt32, asString, asSubfields, asSubfieldsList, asUint32, scanFields } from "./proto"
import { CMD_APPLY_WIFI_CONFIG, CMD_GET_WIFI_STATUS, encodeCmdSetConfig } from "./network_config";
import { encodeCmdStaticIpConfig } from "./intf_settings";

// TODO 
// - check security of passing around passphrase in code (should be fine?)
// - ensure failed post request doesn't increment AES counter/ensure counter sync
// - test using server on localhost/UTs
// - static ip fields, check boxes, radio button states are not retained if STA auth fails 

function hexdump(input, bytesPerLine = 16) {
  const bytes = input instanceof ArrayBuffer
    ? new Uint8Array(input)
    : new Uint8Array(input.buffer, input.byteOffset, input.byteLength);

  const lines = [];

  for (let offset = 0; offset < bytes.length; offset += bytesPerLine) {
    const chunk = bytes.subarray(offset, offset + bytesPerLine);

    // 1. Offset column (8-digit hex)
    const addr = offset.toString(16).padStart(8, '0');

    // 2. Hex columns (grouped in two sets of 8 bytes)
    const hexParts = [];
    for (let i = 0; i < bytesPerLine; i++) {
      if (i === 8) hexParts.push(''); // extra space at midpoint
      hexParts.push(
        i < chunk.length ? chunk[i].toString(16).padStart(2, '0') : '  '
      );
    }

    // 3. Printable ASCII column
    const ascii = Array.from(chunk, (b) =>
      b >= 0x20 && b <= 0x7e ? String.fromCharCode(b) : '.'
    ).join('');

    lines.push(`${addr}  ${hexParts.join(' ')}  |${ascii}|`);
  }

  return lines.join('\n');
}

const enc = new TextEncoder();
const dec = new TextDecoder();

function bytesEqual(a, b) {
  if (a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a[i] ^ b[i];
  return diff === 0;
}

function incrementCounterBe(counter) {
  const next = new Uint8Array(counter);
  for (let i = next.length - 1; i >= 0; i--) {
    next[i] = (next[i] + 1) & 0xff;
    if (next[i] !== 0) break;
  }
  return next; 
}

class AesCtrCipher {
  constructor(keyBytes, ivBytes) {
    this.roundKeys = new Uint8Array(keyBytes);
    this.counter = new Uint8Array(ivBytes);
    this.keystream = new Uint8Array(16);
    this.ksOffset = 16; // force fresh block on first use
  }

  crypt(data) {
    const input = data instanceof Uint8Array ? data : new Uint8Array(data);
    const out = new Uint8Array(input.length);
    const zeros = new Uint8Array(16);

    for (let i = 0; i < input.length; i++) {
      if (this.ksOffset >= 16) {
        this.keystream = ctr(this.roundKeys, this.counter).encrypt(zeros);
        this.counter = incrementCounterBe(this.counter);
        this.ksOffset = 0;
      }
      out[i] = input[i] ^ this.keystream[this.ksOffset++];
    }
    return out;
  }
}

// ---------------------------------------------------------------------------
// 3. Protocomm SECURITY_1 Client
// ---------------------------------------------------------------------------
class ProtocommSecurity1Client {
  constructor() {
    this.cipher = null;
    this.sessionReady = false;
  }

  async post(endpoint, bytes) {
    const resp = await fetch(`/${endpoint}`, {
      method: "POST",
      headers: { "Content-Type": "application/x-protobuf" },
      body: bytes,
      credentials: "same-origin",
    });
    if (!resp.ok) throw new Error(`HTTP ${resp.status} on /${endpoint}`);
    return new Uint8Array(await resp.arrayBuffer());
  }

  async initSession() {
    this.sessionReady = false;
    const { secretKey: clientPriv, publicKey: clientPub } = x25519.keygen();

    const sc0Buf = encodeSessionCmd0(clientPub);
    let sessData = scanFields(await this.post("prov-session", sc0Buf));
    if (asInt(sessData, 2, -1) !== 1) {
      throw new Error("Security version mismatch");
    }
    const resp0Val = asSubfields(asSubfields(sessData, 11), 21);
    if (!resp0Val) {
      throw new Error("Invalid SessionResp0 response");
    }
    if (asInt(resp0Val, 1, 0) !== 0) {
      throw new Error("SessionCmd0 failed");
    }

    const devicePubkey = asBytes(resp0Val, 2);
    const deviceRandom = asBytes(resp0Val, 3);
    const shared = x25519.getSharedSecret(clientPriv, devicePubkey);
    this.cipher = new AesCtrCipher(shared, deviceRandom);
    const verifyEnc = this.cipher.crypt(devicePubkey);

    const sc1Buf = encodeSessionCmd1(verifyEnc);
    sessData = scanFields(await this.post("prov-session", sc1Buf));
    if (asInt(sessData, 2, -1) !== 1) {
      throw new Error("Security version mismatch");
    }
    const resp1Val = asSubfields(asSubfields(sessData, 11), 23);
    if (!resp1Val) {
      throw new Error("Invalid SessionResp1 response");
    }
    if (asInt(resp1Val, 1, 0) !== 0) {
      throw new Error("SessionCmd1 failed");
    }

    const deviceVerifyData = asBytes(resp1Val, 3);
    const decrypted = this.cipher.crypt(deviceVerifyData);
    if (!bytesEqual(decrypted, clientPub)) {
      throw new Error("SECURITY_1 peer verification failed");
    }

    this.sessionReady = true;
  }

  async send(endpoint, payloadBytes) {
    if (!this.sessionReady || !this.cipher) throw new Error("Secure session not established");
    const encReq = this.cipher.crypt(payloadBytes);    
    const encResp = await this.post(endpoint, encReq);
    const plainResp = this.cipher.crypt(encResp);
    if (plainResp.length === 0) {
      throw new Error(`Empty decrypted response from /${endpoint}`);
    }
    return plainResp;
  }
}

// ---------------------------------------------------------------------------
// 4. Provisioning Endpoints & UI State Machine
// ---------------------------------------------------------------------------
const Endpoints = {
  async startScan(client) {
    const resp = scanFields(await client.send("prov-scan", CMD_SCAN_WIFI_START));
    if (asInt(resp, 2, 0) !== 0) {
      throw new Error("Failed to start Wi-Fi scan.");
    }
  },

  async getScanStatus(client) {
    const resp = scanFields(await client.send("prov-scan", CMD_SCAN_WIFI_STATUS));
    if(asInt(resp, 2, 0) !== 0) {
      throw new Error("Failed to get scan status");
    }
    const status = asSubfields(resp, 13);
    if (!status) {
      throw new Error("Invalid scan status");
    }

    return { 
      scanDone: asInt(status, 1, 0) !== 0, 
      numResults: asInt(status, 2, 0) 
    };
  },

  async getScanResults(client, numResults) {
    const resultsReqBuf = encodeCmdScanWifiResult(numResults);
    const resultsResp = scanFields(await client.send("prov-scan", resultsReqBuf));
    if (asInt(resultsResp, 2, 0) !== 0) {
      throw new Error("Failed to get wifi scan results");
    }

    const results = asSubfieldsList(asSubfields(resultsResp, 15), 1);
    const aps = results.map((e) => ({
      ssid: asString(e, 1, ""),
      channel: asInt(e, 2, 0),
      rssi: asInt32(e, 3, -100),
      bssid: asBytes(e, 4),
      auth: asInt(e, 5, 0)
    }));
    aps.sort((lh, rh) => rh.rssi - lh.rssi);
    return aps;
  },

  async setIntfSettings(client, mode, staticIp) {
    console.log("staticIp:", staticIp);
    const intfSettingsBuf = encodeCmdStaticIpConfig(mode, staticIp);
    console.log(hexdump(intfSettingsBuf));
    const resp = scanFields(await client.send("intf-settings", intfSettingsBuf));
    if (asUint32(resp, 1, 0) !== 0) {
      throw new Error(asString(resp, 2, null) || "Device rejected IP settings");
    }
  },

  async setWifiConfig(client, ssid, passphrase) {
    const wifiConfigBuf = encodeCmdSetConfig({ssid, passphrase});
    const resp = scanFields(await client.send("prov-config", wifiConfigBuf));
    const r = asSubfields(resp, 13);
    if (!r || asUint32(r, 1, 0) !== 0) {
      throw new Error("Failed to store WiFi credentials");
    }
  },

  async applyWifiConfig(client) {
    const resp = scanFields(await client.send("prov-config", CMD_APPLY_WIFI_CONFIG));
    const respVal = asSubfields(resp, 15);
    if (!respVal || asUint32(respVal, 1, 0) !== 0) {
      throw new Error("Failed to apply Wi-Fi configuration");
    }
  },

  async getWifiStatus(client) {
    const resp = scanFields(await client.send("prov-config", CMD_GET_WIFI_STATUS));
    const respVal = asSubfields(resp, 11);
    if (!respVal || asUint32(respVal, 1, 0) !== 0) {
      throw new Error("Failed to get WiFi status");
    }

    let failReason = 0;
    let ipAddr = "";
    const staState = asUint32(respVal, 2, 0);
    if (staState === 3) { // connection failed
      failReason = asUint32(respVal, 10, -1);
    } else if (staState === 0) {
      const connectedState = asSubfields(respVal, 11);
      ipAddr = connectedState ? asString(connectedState, 1, "") : "";
    }

    return { staState, failReason, ipAddr };
  },
};

function parseIpv4(str) {
  const parts = str.trim().split(".");
  if (parts.length !== 4) return null;
  const nums = parts.map((p) => (/^\d+$/.test(p) ? Number(p) : -1));
  if (nums.some((n) => n < 0 || n > 255)) return null;
  return ((nums[0] << 24) | (nums[1] << 16) | (nums[2] << 8) | nums[3]) >>> 0;
}

function validateStaticIp({ ip, netmask, gateway, dnsPrimary, dnsSecondary }) {
  const ipNum = parseIpv4(ip);
  const maskNum = parseIpv4(netmask);
  const gwNum = parseIpv4(gateway);
  if (ipNum === null) return "Invalid IPv4 address.";
  if (maskNum === null) return "Invalid netmask.";
  if (gwNum === null) return "Invalid gateway address.";
  if (parseIpv4(dnsPrimary) === null) return "Invalid Primary DNS address.";
  if (dnsSecondary && parseIpv4(dnsSecondary) === null) return "Invalid Secondary DNS address.";
  if ((ipNum & maskNum) !== (gwNum & maskNum)) return "IP address and gateway must be in the same subnet.";
  return null;
}

const client = new ProtocommSecurity1Client();
let selectedNetwork = null;
let isHidden = false;
let busy = false;
let pollTimer = null;

const ui = {
  globalError: document.getElementById("global-error"),
  rescanBtn: document.getElementById("rescan-btn"),
  scanStatus: document.getElementById("scan-status"),
  scanList: document.getElementById("scan-list"),
  hiddenToggle: document.getElementById("hidden-ssid-toggle"),
  form: document.getElementById("prov-form"),
  manualSsidGroup: document.getElementById("manual-ssid-group"),
  ssidInput: document.getElementById("ssid-input"),
  passwordGroup: document.getElementById("password-group"),
  passwordInput: document.getElementById("password-input"),
  ipModeRadios: document.querySelectorAll('input[name="ip-mode"]'),
  staticFields: document.getElementById("static-ip-fields"),
  ipInput: document.getElementById("ip-input"),
  netmaskInput: document.getElementById("netmask-input"),
  gatewayInput: document.getElementById("gateway-input"),
  dns1Input: document.getElementById("dns1-input"),
  dns2Input: document.getElementById("dns2-input"),
  submitBtn: document.getElementById("submit-btn"),
  modal: document.getElementById("status-modal"),
  modalTitle: document.getElementById("modal-title"),
  modalIcon: document.getElementById("modal-icon"),
  modalText: document.getElementById("modal-status-text"),
  modalError: document.getElementById("modal-error"),
  modalCloseBtn: document.getElementById("modal-close-btn"),
};

function setBusy(nextBusy) {
  busy = nextBusy;
  for (const el of [
    ui.rescanBtn, ui.hiddenToggle, ui.ssidInput, ui.passwordInput,
    ui.ipInput, ui.netmaskInput, ui.gatewayInput, ui.dns1Input, ui.dns2Input, ui.submitBtn,
  ]) el.disabled = nextBusy;
  ui.ipModeRadios.forEach((r) => (r.disabled = nextBusy));
  ui.scanList.querySelectorAll(".scan-item").forEach((el) => el.classList.toggle("disabled", nextBusy));
  if (!nextBusy) updateSubmitEnabled();
}

function showError(msg) {
  ui.globalError.textContent = msg || "";
  ui.globalError.classList.toggle("hidden", !msg);
}

function getIpMode() {
  return document.querySelector('input[name="ip-mode"]:checked')?.value || "dhcp";
}

function updateSubmitEnabled() {
  if (busy) {
    ui.submitBtn.disabled = true;
    return;
  }
  const ssid = isHidden ? ui.ssidInput.value.trim() : selectedNetwork?.ssid || "";
  ui.submitBtn.disabled = ssid.length === 0;
}

function renderScanResults(results) {
  ui.scanList.innerHTML = "";
  if (!results.length) {
    const li = document.createElement("li");
    li.className = "scan-item disabled";
    li.textContent = "No networks found";
    ui.scanList.appendChild(li);
    return;
  }

  for (const net of results) {
    const li = document.createElement("li");
    li.className = "scan-item";
    if (!isHidden && selectedNetwork?.ssid === net.ssid) li.classList.add("selected");
    const name = document.createElement("span");
    name.textContent = net.ssid;
    const meta = document.createElement("span");
    meta.className = "scan-meta";
    meta.textContent = `${net.auth === 0 ? "Open" : "Secured"} · ${net.rssi} dBm`;
    li.append(name, meta);
    li.addEventListener("click", () => {
      if (busy) return;
      isHidden = false;
      ui.hiddenToggle.checked = false;
      ui.manualSsidGroup.classList.add("hidden");
      selectedNetwork = net;
      ui.scanList.querySelectorAll(".scan-item").forEach((el) => el.classList.remove("selected"));
      li.classList.add("selected");
      ui.passwordGroup.classList.toggle("hidden", net.auth === 0);
      if (net.auth !== 0) ui.passwordInput.focus();
      updateSubmitEnabled();
    });
    ui.scanList.appendChild(li);
  }
}

function showModal(title, text, mode = "pending", errorText = "") {
  ui.modal.classList.remove("hidden");
  ui.modalTitle.textContent = title;
  ui.modalText.textContent = text;
  ui.modalIcon.className = "svg-wrapper";
  if (mode === "success") ui.modalIcon.classList.add("success");
  if (mode === "error") ui.modalIcon.classList.add("error");
  ui.modalIcon.innerHTML =
    mode === "pending"
      ? '<div class="loading-dots"><span>.</span><span>.</span><span>.</span></div>'
      : mode === "success"
        ? "&#10003;"
        : "&#10007;";
  ui.modalError.textContent = errorText;
  ui.modalError.classList.toggle("hidden", !errorText);
  ui.modalCloseBtn.classList.toggle("hidden", mode !== "error");
}

async function runScan() {
  setBusy(true);
  showError("");
  ui.scanStatus.classList.remove("hidden");
  try {
    await Endpoints.startScan(client);

    let scanDone = false;
    let numResults = 0;
    while (!scanDone) { // TODO have a timeout for this
      await new Promise((resolve) => setTimeout(resolve, 1500));
      const { scanDone: done, numResults: num } = await Endpoints.getScanStatus(client);
      scanDone = done;
      numResults = num;
    }

    renderScanResults(await Endpoints.getScanResults(client, numResults));
  } catch (err) {
    showError(`Scan failed: ${err.message}`);
  } finally {
    ui.scanStatus.classList.add("hidden");
    setBusy(false);
  }
}

async function pollConnectionStatus(expectedIp) {
  let attempts = 0;
  let stopped = false;
  let timerId = null;

  const stop = () => {
    stopped = true;
    if (timerId !== null) {
      clearTimeout(timerId);
      timerId = null;
    }
  };

  const scheduleNext = (delayMs = 1500) => {
    if (!stopped) {
      timerId = setTimeout(tick, delayMs);
    }
  };

  const tick = async () => {
    if (stopped) return;
    attempts += 1;

    try {
      const { staState, failReason, ipAddr } = await Endpoints.getWifiStatus(client);

      if (staState === 0) {
        stop();
        showModal("Connected", `Connected (${ipAddr || expectedIp || "DHCP"}).`, "success");
        return;
      }

      if (staState === 3) {
        stop();
        setBusy(false);
        showModal(
          "Connection Failed",
          "Unable to connect.",
          "error",
          failReason === 0 ? "Authentication failed." : "Network not found."
        );
        return;
      }

      if (attempts >= 20) {
        stop();
        setBusy(false);
        showModal("Timed Out", "No confirmation from device.", "error", "Retry provisioning.");
        return;
      }

      scheduleNext(1500);
    } catch (err) {
      console.error("Exception in getWifiStatus", err.message);

      if (attempts >= 10) {
        stop();
        showModal("Configuration Sent", "AP may have closed after STA connected.", "success");
        return;
      }

      // CTR state is likely out of sync after a transport/decode error;
      // either re-handshake here if your client supports it, or stop and prompt retry.
      stop();
      setBusy(false);
      showModal(
        "Provisioning Link Lost",
        "Encrypted session lost sync while polling status.",
        "error",
        "Reconnect and retry."
      );
    }
  };

  tick();
}

ui.hiddenToggle.addEventListener("change", () => {
  isHidden = ui.hiddenToggle.checked;
  ui.manualSsidGroup.classList.toggle("hidden", !isHidden);
  if (isHidden) {
    selectedNetwork = null;
    ui.scanList.querySelectorAll(".scan-item").forEach((el) => el.classList.remove("selected"));
    ui.passwordGroup.classList.remove("hidden");
    ui.ssidInput.focus();
  } else {
    ui.passwordGroup.classList.add("hidden");
  }
  updateSubmitEnabled();
});

ui.ssidInput.addEventListener("input", updateSubmitEnabled);
ui.ipModeRadios.forEach((r) => r.addEventListener("change", () => {
  ui.staticFields.classList.toggle("hidden", getIpMode() !== "static");
}));
ui.rescanBtn.addEventListener("click", () => !busy && runScan());
ui.modalCloseBtn.addEventListener("click", () => ui.modal.classList.add("hidden"));

ui.form.addEventListener("submit", async (ev) => {
  ev.preventDefault();
  if (busy) return;
  showError("");
  const ssid = isHidden ? ui.ssidInput.value.trim() : (selectedNetwork?.ssid || "");
  const password = ui.passwordInput.value;
  const mode = getIpMode();
  if (!ssid) return showError("Select a network or enter a hidden SSID.");

  let staticIp = null;
  let ipMode = 0;
  if (mode === "static") {
    ipMode = 1;
    staticIp = {
      ip: ui.ipInput.value.trim(),
      netmask: ui.netmaskInput.value.trim(),
      gateway: ui.gatewayInput.value.trim(),
      dnsPrimary: ui.dns1Input.value.trim(),
      dnsSecondary: ui.dns2Input.value.trim(),
    };
    const errMsg = validateStaticIp(staticIp);
    if (errMsg) return showError(errMsg);
  }

  setBusy(true);
  showModal("Connecting...", "Sending IP configuration...", "pending");
  try {
    await Endpoints.setIntfSettings(client, ipMode, staticIp);
    showModal("Connecting...", "Sending Wi-Fi credentials...", "pending");
    await Endpoints.setWifiConfig(client, ssid, password);
    await Endpoints.applyWifiConfig(client);
    showModal("Connecting...", `Joining "${ssid}"...`, "pending");
    pollConnectionStatus(staticIp?.ip || "");
  } catch (err) {
    setBusy(false);
    showModal("Error", "Provisioning failed.", "error", err.message);
  }
});

(async () => {
  setBusy(true);
  try {
    await client.initSession();
    await runScan();
  } catch (err) {
    showError(`Session init failed: ${err.message}`);
    setBusy(false);
  }
})();