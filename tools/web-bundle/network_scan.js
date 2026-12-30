export const CMD_SCAN_WIFI_START = new Uint8Array([
  0x52, 0x02, 0x18, 0x04
]);

export const CMD_SCAN_WIFI_STATUS = new Uint8Array([
  0x08, 0x02
]);

const CMD_SCAN_WIFI_RESULT_TEMPLATE = new Uint8Array([
  0x08, 0x04, 0x72, 0x02, 0x10, 0x00
]);
const CMD_SCAN_WIFI_RESULT_OFFSET = 5;

export const encodeCmdScanWifiResult = (numResults) => {
  const out = CMD_SCAN_WIFI_RESULT_TEMPLATE.slice();
  out[CMD_SCAN_WIFI_RESULT_OFFSET] = numResults;
  return out;
}