import { concatBytes, encodeBytesField, encodeUint32Field } from "./proto";

const te = new TextEncoder();

export function encodeCmdSetConfig({ ssid, passphrase = "", bssid = null, channel = 0 }) {
  const ssidBytes = typeof ssid === "string" ? te.encode(ssid) : ssid;
  const passBytes = typeof passphrase === "string" ? te.encode(passphrase) : passphrase;

  if (!ssidBytes?.length) {
    throw new Error("SSID is required");
  }

  const cmdParts = [encodeBytesField(1, ssidBytes)];
  if (passBytes?.length) {
    cmdParts.push(encodeBytesField(2, passBytes));
  }
  if (bssid?.length) {
    cmdParts.push(encodeBytesField(3, bssid));
  }
  if (channel > 0) {
    cmdParts.push(encodeUint32Field(4, channel));
  }

  const cmdSetConfig = concatBytes(cmdParts);

  return concatBytes([
    encodeUint32Field(1, 2), // msg = TypeCmdSetConfig (2)
    encodeBytesField(12, cmdSetConfig), // cmd_set_config (field 12)
  ]);
}

export const CMD_APPLY_WIFI_CONFIG = new Uint8Array([0x08, 0x04]);

// CmdGetWifiStatus message is actually empty but
// esp protocomm_httpd uri handler disallows Content-Length: 0
// This is a non-existent field number that effectively gets 
// truncated on the esp side
export const CMD_GET_WIFI_STATUS = new Uint8Array([0xba, 0x01, 0x00]);