import { concatBytes, encodeBytesField, encodeStringField, encodeUint32Field } from "./proto";

const te = new TextEncoder();

function ipv4ToBytes(str) {
  const parts = str.trim().split('.');
  
  const out = new Uint8Array(4);
  for (let i = 0; i < 4; i++) {
    const p = parts[i];
    const val = Number(p);
    out[i] = val;
  }
  return out;
}

export function encodeCmdStaticIpConfig(mode, ipConfig) {
  if (mode === 0) { // auto
    // Can't send empty, which auto would be so send mode=0
    return new Uint8Array([0x08, 0x00])
  } else {
    const {
      ip = "",
      netmask = "",
      gateway = "",
      dnsPrimary = "",
      dnsSecondary = ""
    } = ipConfig ?? {};

    const cmdParts = [];
    // field 1 is ip type, 0 is ipv4 which is only type supported for now

    if (ip?.length) {
      cmdParts.push(encodeBytesField(2, ipv4ToBytes(ip)));
    }
    if (netmask?.length) {
      cmdParts.push(encodeBytesField(3, ipv4ToBytes(netmask)));
    }
    if (gateway?.length) {
      cmdParts.push(encodeBytesField(4, ipv4ToBytes(gateway)));
    }
    if (dnsPrimary?.length) {
      cmdParts.push(encodeBytesField(5, ipv4ToBytes(dnsPrimary)));
    }
    if (dnsSecondary?.length) {
      cmdParts.push(encodeBytesField(6, ipv4ToBytes(dnsSecondary)));
    }

    const staticIp = concatBytes(cmdParts);
    return concatBytes([
      encodeUint32Field(1, 1), // static ip
      encodeBytesField(2, staticIp)
    ]);
  }
}
