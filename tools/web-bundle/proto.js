const td = new TextDecoder();

function readVarint(buf, pos) {
  let val = 0;
  let shift = 0;
  while (pos < buf.length) {
    const b = buf[pos++];
    // Keep within safe JS integer range; use BigInt if you ever need 64-bit.
    if (shift < 53) {
      val += (b & 0x7f) * 2 ** shift;
    }
    if ((b & 0x80) === 0) {
      return [val, pos];
    }
    shift += 7;
    if (shift > 63) { 
      throw new Error("Varint overflow");
    }
  }
  throw new Error("Truncated varint");
}

function skipField(buf, pos, wireType) {
  switch (wireType) {
    case 0: return readVarint(buf, pos)[1]; // varint
    case 1: return pos + 8;                 // 64-bit
    case 2: {                               // length-delimited
      const [len, next] = readVarint(buf, pos);
      return next + len;
    }
    case 5: return pos + 4;                 // 32-bit
    default: throw new Error(`Unsupported wire type ${wireType}`);
  }
}

export function scanFields(buf) {
  const fields = new Map(); // fieldNum -> Array<{ wireType, value }>
  let pos = 0;

  while (pos < buf.length) {
    const [tag, afterTag] = readVarint(buf, pos);
    const fieldNum = tag >>> 0 ? Math.floor(tag / 8) : 0;
    const wireType = tag & 0x07;
    pos = afterTag;

    if (wireType === 0) {
      const [v, next] = readVarint(buf, pos);
      pos = next;
      (fields.get(fieldNum) ?? fields.set(fieldNum, []).get(fieldNum)).push({ wireType, value: v });
    } else if (wireType === 2) {
      const [len, next] = readVarint(buf, pos);
      const slice = buf.subarray(next, next + len);
      pos = next + len;
      (fields.get(fieldNum) ?? fields.set(fieldNum, []).get(fieldNum)).push({ wireType, value: slice });
    } else if (wireType === 5 && pos + 4 <= buf.length) {
      const view = new DataView(buf.buffer, buf.byteOffset + pos, 4);
      pos += 4;
      (fields.get(fieldNum) ?? fields.set(fieldNum, []).get(fieldNum)).push({ wireType, value: view.getUint32(0, true) });
    } else {
      pos = skipField(buf, pos, wireType);
    }
  }

  return fields;
}

function getLastScalar(fields, fieldNum) {
  const entries = fields.get(fieldNum);
  if (!entries) return undefined;
  for (let i = entries.length - 1; i >= 0; i--) {
    const e = entries[i];
    if (e.wireType === 0 || e.wireType === 5) return e.value;
  }
  return undefined;
}

export const asUint32 = (fields, fieldNum, defaultValue = 0) => {
  const v = getLastScalar(fields, fieldNum);
  return v === undefined ? defaultValue : v >>> 0;
};

export const asInt32 = (fields, fieldNum, defaultValue = 0) => {
  const v = getLastScalar(fields, fieldNum);
  return v === undefined ? defaultValue : v | 0;
};

export const asInt = (fields, fieldNum, defaultValue = 0) => {
  return asUint32(fields, fieldNum, defaultValue);
};

export const asBytes = (fields, fieldNum, defaultValue = null) => {
  const entries = fields.get(fieldNum);
  if (!entries) return defaultValue;
  for (let i = entries.length - 1; i >= 0; i--) {
    if (entries[i].wireType === 2) return entries[i].value;
  }
  return defaultValue;
};

export const asString = (fields, fieldNum, defaultValue = "") => {
  const bytes = asBytes(fields, fieldNum, null);
  return bytes ? td.decode(bytes) : defaultValue;
};

export const asSubfields = (fields, fieldNum) => {
  const bytes = asBytes(fields, fieldNum, null);
  return bytes ? scanFields(bytes) : null;
};

export const asSubfieldsList = (fields, fieldNum) => {
  const entries = fields.get(fieldNum);
  if (!entries) return [];
  const out = [];
  for (const e of entries) {
    if (e.wireType === 2) out.push(scanFields(e.value));
  }
  return out;
};

const te = new TextEncoder();

export function encodeVarint(value) {
  if (!Number.isInteger(value) || value < 0) {
    throw new RangeError(`Varint requires non-negative integer, got ${value}`);
  }
  const out = [];
  let v = value;
  while (v >= 0x80) {
    out.push((v & 0x7f) | 0x80);
    v = Math.floor(v / 128);
  }
  out.push(v);
  return Uint8Array.from(out);
}

function encodeKey(fieldNum, wireType) {
  return encodeVarint(fieldNum * 8 + wireType);
}

export function encodeBytesField(fieldNum, bytes) {
  const key = encodeKey(fieldNum, 2);
  const len = encodeVarint(bytes.length);
  const out = new Uint8Array(key.length + len.length + bytes.length);
  out.set(key, 0);
  out.set(len, key.length);
  out.set(bytes, key.length + len.length);
  return out;
}

export function encodeStringField(fieldNum, str) {
  return encodeBytesField(fieldNum, te.encode(str));
}

export function encodeUint32Field(fieldNum, value) {
  const key = encodeKey(fieldNum, 0);
  const val = encodeVarint(value >>> 0);
  const out = new Uint8Array(key.length + val.length);
  out.set(key, 0);
  out.set(val, key.length);
  return out;
}

export function concatBytes(chunks) {
  const total = chunks.reduce((sum, c) => sum + c.length, 0);
  const out = new Uint8Array(total);
  let offset = 0;
  for (const c of chunks) {
    out.set(c, offset);
    offset += c.length;
  }
  return out;
}
