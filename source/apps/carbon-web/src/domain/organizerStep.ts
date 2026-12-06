export type StepRecord = { id: string; type: string; args: string[] };

/** Small read-only STEP syntax layer for source evidence, not an IFC geometry
 * parser. Quotes, nested aggregates and comments cannot create fake records. */
export function splitStepArguments(raw: string): string[] | null {
  const args: string[] = [];
  let start = 0,
    depth = 0,
    quoted = false;
  for (let i = 0; i < raw.length; i++) {
    const ch = raw[i];
    if (ch === "'") {
      if (quoted && raw[i + 1] === "'") {
        i++;
        continue;
      }
      quoted = !quoted;
    } else if (!quoted) {
      if (ch === '(') depth++;
      if (ch === ')' && --depth < 0) return null;
      if (ch === ',' && depth === 0) {
        args.push(raw.slice(start, i).trim());
        start = i + 1;
      }
    }
  }
  if (quoted || depth !== 0) return null;
  args.push(raw.slice(start).trim());
  return args;
}
export function readOrganizerStep(raw: string): Map<string, StepRecord> | null {
  if (raw.length > 16 * 1024 * 1024) return null;
  const records = new Map<string, StepRecord>();
  let statement = '',
    quoted = false,
    comment = false;
  for (let i = 0; i < raw.length; i++) {
    const ch = raw[i],
      next = raw[i + 1];
    if (comment) {
      if (ch === '*' && next === '/') {
        comment = false;
        i++;
        statement += ' ';
      }
      continue;
    }
    if (!quoted && ch === '/' && next === '*') {
      comment = true;
      i++;
      continue;
    }
    if (ch === "'") {
      statement += ch;
      if (quoted && next === "'") {
        statement += next;
        i++;
        continue;
      }
      quoted = !quoted;
      continue;
    }
    if (ch === ';' && !quoted) {
      const match = /^\s*(#\d+)\s*=\s*(IFC\w+)\s*\(([\s\S]*)\)\s*$/iu.exec(statement);
      if (match) {
        const args = splitStepArguments(match[3]);
        if (!args || records.has(match[1]) || records.size > 500000) return null;
        records.set(match[1], { id: match[1], type: match[2].toUpperCase(), args });
      }
      statement = '';
    } else statement += ch;
  }
  return quoted || comment ? null : records;
}
export function stepString(raw: string | undefined): string | null {
  if (!raw || raw.length > 32002 || !/^'(?:[^']|'')*'$/u.test(raw)) return null;
  let unsupported = false;
  let value = raw.slice(1, -1).replace(/''/gu, "'");
  value = value.replace(/\\X([24])\\([\dA-Fa-f]+)\\X0\\/gu, (_all, mode: string, hex: string) => {
    const size = mode === '2' ? 4 : 8;
    if (hex.length % size) {
      unsupported = true;
      return '';
    }
    const points = hex
      .match(new RegExp(`.{${size}}`, 'gu'))!
      .map((part: string) => parseInt(part, 16));
    if (points.some((p: number) => p > 0x10ffff)) {
      unsupported = true;
      return '';
    }
    return mode === '2' ? String.fromCharCode(...points) : String.fromCodePoint(...points);
  });
  value = value.replace(/\\X\\([\dA-Fa-f]{2})/gu, (_all, hex: string) =>
    String.fromCharCode(parseInt(hex, 16)),
  );
  // Do not silently misread legacy code pages or incomplete escape sequences.
  return unsupported || value.includes('\\') || value.length > 4000 ? null : value;
}
export function stepReferences(raw: string | undefined): string[] {
  if (!raw || !/^\(\s*(?:#\d+\s*(?:,\s*#\d+\s*)*)?\)$/u.test(raw)) return [];
  return raw.match(/#\d+/gu) ?? [];
}
export function projectUnitIds(records: Map<string, StepRecord>): string[] | null {
  const projects = [...records.values()].filter((r) => r.type === 'IFCPROJECT');
  const units = projects.map((p) => records.get(p.args[8]));
  if (!units.length || units.some((u) => u?.type !== 'IFCUNITASSIGNMENT')) return null;
  const sets = units.map((u) => stepReferences(u!.args[0]));
  if (
    sets.some((set) => !set.length) ||
    sets.some((set) => [...set].sort().join(',') !== [...sets[0]].sort().join(','))
  )
    return null;
  return sets[0];
}
export function sourceLengthUnit(records: Map<string, StepRecord>) {
  const assigned = projectUnitIds(records);
  if (!assigned) return null;
  const units = assigned.map((id) => records.get(id)).filter((u) => u?.args[1] === '.LENGTHUNIT.');
  if (units.length !== 1) return null;
  const unit = units[0]!;
  const factors: Record<string, string> = {
    $: '1',
    '.MILLI.': '0.001',
    '.CENTI.': '0.01',
    '.DECI.': '0.1',
    '.KILO.': '1000',
  };
  if (
    unit.type !== 'IFCSIUNIT' ||
    unit.args[0] !== '*' ||
    unit.args[3] !== '.METRE.' ||
    !factors[unit.args[2]]
  )
    return null;
  return { factorM: factors[unit.args[2]], reference: `${unit.id} IFC SI LENGTHUNIT` };
}
