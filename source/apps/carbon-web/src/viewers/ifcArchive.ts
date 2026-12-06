export const IFC_SOURCE_MAX_BYTES = 16 * 1024 * 1024;

/** The same single-member STORE/DEFLATE envelope accepted by the native parser.
 * No archive entry is ever written to a path or fetched from a URL. */
export async function ifcSourceBytes(source: ArrayBuffer) {
  const bytes = new Uint8Array(source);
  if (!bytes.length || bytes.length > IFC_SOURCE_MAX_BYTES)
    throw new Error('Izvirnik IFC presega omejitev prikaza.');
  const view = new DataView(source);
  if (bytes.length < 4 || view.getUint32(0, true) !== 0x04034b50)
    return { bytes, archiveMember: null as string | null };
  const invalid = () => new Error('Arhiv IFCZIP nima podprtega enega varnega člana IFC.');
  if (bytes.length < 103) throw invalid();
  const end = bytes.length - 22;
  if (
    view.getUint32(end, true) !== 0x06054b50 ||
    view.getUint16(end + 4, true) ||
    view.getUint16(end + 6, true) ||
    view.getUint16(end + 8, true) !== 1 ||
    view.getUint16(end + 10, true) !== 1 ||
    view.getUint16(end + 20, true)
  )
    throw invalid();
  const central = view.getUint32(end + 16, true),
    centralSize = view.getUint32(end + 12, true);
  if (
    central > end ||
    centralSize !== end - central ||
    centralSize < 46 ||
    view.getUint32(central, true) !== 0x02014b50
  )
    throw invalid();
  const nameLength = view.getUint16(central + 28, true),
    extraLength = view.getUint16(central + 30, true),
    commentLength = view.getUint16(central + 32, true),
    flags = view.getUint16(central + 8, true),
    method = view.getUint16(central + 10, true),
    compressed = view.getUint32(central + 20, true),
    expanded = view.getUint32(central + 24, true),
    crc = view.getUint32(central + 16, true),
    attributes = view.getUint32(central + 38, true),
    mode = (attributes >>> 16) & 0o170000;
  if (
    view.getUint16(central + 6, true) > 20 ||
    flags & ~0x0800 ||
    (method !== 0 && method !== 8) ||
    view.getUint16(central + 34, true) ||
    view.getUint32(central + 42, true) ||
    (mode !== 0 && mode !== 0o100000) ||
    attributes & 0x10 ||
    nameLength < 5 ||
    nameLength > 128 ||
    nameLength + extraLength + commentLength !== centralSize - 46 ||
    !compressed ||
    !expanded ||
    expanded > IFC_SOURCE_MAX_BYTES
  )
    throw invalid();
  const name = new TextDecoder('utf-8', { fatal: true }).decode(
    bytes.subarray(central + 46, central + 46 + nameLength),
  );
  if (!/^[A-Za-z0-9_-][A-Za-z0-9_.-]*\.ifc$/iu.test(name) || name.includes('..')) throw invalid();
  function extra(offset: number, length: number) {
    const limit = offset + length;
    if (limit > bytes.length) throw invalid();
    while (offset < limit) {
      if (limit - offset < 4) throw invalid();
      const size = view.getUint16(offset + 2, true);
      if (view.getUint16(offset, true) === 1 || size > limit - offset - 4) throw invalid();
      offset += size + 4;
    }
  }
  extra(central + 46 + nameLength, extraLength);
  if (
    central < 30 ||
    view.getUint16(4, true) !== view.getUint16(central + 6, true) ||
    view.getUint16(6, true) !== flags ||
    view.getUint16(8, true) !== method ||
    view.getUint32(14, true) !== crc ||
    view.getUint32(18, true) !== compressed ||
    view.getUint32(22, true) !== expanded ||
    view.getUint16(26, true) !== nameLength
  )
    throw invalid();
  const localExtra = view.getUint16(28, true),
    start = 30 + nameLength + localExtra;
  if (
    start > central ||
    compressed !== central - start ||
    bytes.subarray(30, 30 + nameLength).some((b, i) => b !== bytes[central + 46 + i]) ||
    (method === 0 && compressed !== expanded)
  )
    throw invalid();
  extra(30 + nameLength, localExtra);
  let result = bytes.slice(start, central);
  if (method === 8) {
    const reader = new Blob([result])
      .stream()
      .pipeThrough(new DecompressionStream('deflate-raw'))
      .getReader();
    const output = new Uint8Array(expanded);
    let used = 0;
    try {
      for (;;) {
        const { done, value } = await reader.read();
        if (done) break;
        if (value.length > expanded - used) {
          await reader.cancel();
          throw invalid();
        }
        output.set(value, used);
        used += value.length;
      }
    } finally {
      reader.releaseLock();
    }
    if (used !== expanded) throw invalid();
    result = output;
  }
  let checksum = 0xffffffff;
  for (const value of result) {
    checksum ^= value;
    for (let n = 0; n < 8; n++) checksum = (checksum >>> 1) ^ (checksum & 1 ? 0xedb88320 : 0);
  }
  if ((checksum ^ 0xffffffff) >>> 0 !== crc) throw invalid();
  return { bytes: result, archiveMember: name };
}
