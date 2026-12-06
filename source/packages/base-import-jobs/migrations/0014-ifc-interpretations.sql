-- Explicit owner migration; never executed by API/worker startup.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,14);
ALTER TABLE carbon.records DROP CONSTRAINT IF EXISTS records_namespace_check;
ALTER TABLE carbon.records ADD CONSTRAINT records_namespace_check
 CHECK(namespace IN('base','whole_life','quantity','epd_rt','ifc_rt'));
-- Receipts use immutable carbon.records. A private ifc_rt/source_material_use
-- head keyed by source MU UUID gives an atomic single-interpretation guard.
-- This namespace is deliberately absent from current calculation input roots.
INSERT INTO carbon.schema_migrations(version) VALUES(14) ON CONFLICT DO NOTHING;
COMMIT;
