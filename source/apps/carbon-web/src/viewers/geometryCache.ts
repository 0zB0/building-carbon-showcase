import type { IfcGeometryProvenance } from './ifcConversion';
export type PreparedGeometry = { blob: Blob; provenance: IfcGeometryProvenance };

/** Page-scoped LRU. Never retains live scenes, workers or raw IFC bytes. */
export class GeometryCache {
  private entries = new Map<string, PreparedGeometry>();
  constructor(
    private readonly maxBytes = 16 * 1024 * 1024,
    private readonly maxEntries = 3,
  ) {}
  get(hash: string) {
    const value = this.entries.get(hash);
    if (value) {
      this.entries.delete(hash);
      this.entries.set(hash, value);
    }
    return value;
  }
  set(value: PreparedGeometry) {
    const key = value.provenance.sourceHash;
    this.entries.delete(key);
    if (value.blob.size > this.maxBytes) return;
    this.entries.set(key, value);
    while (this.entries.size > this.maxEntries || this.bytes > this.maxBytes)
      this.entries.delete(this.entries.keys().next().value!);
  }
  get bytes() {
    return [...this.entries.values()].reduce((n, v) => n + v.blob.size, 0);
  }
  clear() {
    this.entries.clear();
  }
}
