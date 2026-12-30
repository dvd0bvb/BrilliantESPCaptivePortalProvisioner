const SC0_TEMPLATE = new Uint8Array([
  0x10, 0x01,                   // sec_ver = SecScheme1 (1)
  0x5a, 0x25,                   // proto.sec1 (field 11), 39 bytes
  0xa2, 0x01, 0x22, 0x0a, 0x20, // Sec1Payload.sc0 (34) -> client_pubkey (32)
  ...new Uint8Array(32),
]);
const SC0_KEY_OFFSET = 9;

export function encodeSessionCmd0(clientPubkey) {
  const out = SC0_TEMPLATE.slice();
  out.set(clientPubkey, SC0_KEY_OFFSET);
  return out;
}

const SC1_TEMPLATE = new Uint8Array([
  0x10, 0x01,                         // sec_ver = SecScheme1 (1)
  0x5a, 0x27,                         // proto.sec1 (field 11), 39 bytes
  0x08, 0x02,                         // msg = Session_Command1 (2)
  0xb2, 0x01, 0x22, 0x12, 0x20,       // Sec1Payload.sc1 (34) -> client_verify_data
  ...new Uint8Array(32),
]);
const SC1_VERIFY_OFFSET = 11;

export function encodeSessionCmd1(verifyData) {
  const out = SC1_TEMPLATE.slice();
  out.set(verifyData, SC1_VERIFY_OFFSET);
  return out;
}