-- Explicit owner operation on the reviewed schema16 predecessor; no startup DDL.
-- Shared storage holds at most 30000 staged rows for one snapshot. Native gates
-- still enforce legacy10000, verified average-v2 BASE20000 and EXT30000 limits.
-- No columns, keys, immutable triggers, roles or grants change.
BEGIN;
SET LOCAL search_path=pg_catalog;
SELECT pg_advisory_xact_lock(1840911,17);
LOCK TABLE carbon.calculation_lines,carbon.calculation_snapshots IN ACCESS EXCLUSIVE MODE;
DO $$
DECLARE
 latest integer;
 first_version integer;
 migration_count bigint;
 bound integer;
BEGIN
 SELECT max(version),min(version),count(*) INTO latest,first_version,migration_count
 FROM carbon.schema_migrations;
 IF first_version IS DISTINCT FROM 1 OR latest NOT IN(16,17) OR migration_count<>latest THEN
  RAISE EXCEPTION 'CALCULATION_CAPACITY_SCHEMA_PREDECESSOR_REQUIRED';
 END IF;
 bound:=CASE WHEN latest=16 THEN 10000 ELSE 30000 END;
 IF NOT EXISTS(
  SELECT 1 FROM pg_constraint
  WHERE conrelid='carbon.calculation_lines'::regclass
   AND conname='calculation_lines_ordinal_check' AND contype='c'
   AND convalidated AND conislocal AND coninhcount=0 AND NOT connoinherit
   AND pg_get_expr(conbin,conrelid)=format('((ordinal >= 0) AND (ordinal < %s))',bound)
 ) OR NOT EXISTS(
  SELECT 1 FROM pg_constraint
  WHERE conrelid='carbon.calculation_snapshots'::regclass
   AND conname='calculation_snapshots_line_count_check' AND contype='c'
   AND convalidated AND conislocal AND coninhcount=0 AND NOT connoinherit
   AND pg_get_expr(conbin,conrelid)=format('((line_count >= 0) AND (line_count <= %s))',bound)
 ) THEN
  RAISE EXCEPTION 'CALCULATION_CAPACITY_CONSTRAINT_DRIFT';
 END IF;
 IF latest=16 THEN
  ALTER TABLE carbon.calculation_lines DROP CONSTRAINT calculation_lines_ordinal_check;
  ALTER TABLE carbon.calculation_lines ADD CONSTRAINT calculation_lines_ordinal_check
   CHECK(ordinal>=0 AND ordinal<30000);
  ALTER TABLE carbon.calculation_snapshots DROP CONSTRAINT calculation_snapshots_line_count_check;
  ALTER TABLE carbon.calculation_snapshots ADD CONSTRAINT calculation_snapshots_line_count_check
   CHECK(line_count BETWEEN 0 AND 30000);
  INSERT INTO carbon.schema_migrations(version) VALUES(17);
 END IF;
END $$;
COMMIT;
