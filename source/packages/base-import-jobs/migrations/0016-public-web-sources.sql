-- Explicit owner migration; API and worker never apply migrations at startup.
-- Add the already specified BASE web import to the original intent constraint.
-- Existing identities, source ownership, rows, immutable triggers and indexes
-- retain their meanings. No tables, namespaces or columns are introduced.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,16);
ALTER TABLE carbon.base_import_intents
 DROP CONSTRAINT IF EXISTS base_import_intents_import_kind_check;
ALTER TABLE carbon.base_import_intents
 ADD CONSTRAINT base_import_intents_import_kind_check
 CHECK(import_kind IN('epd_pdf','openepd','ilcd_epd','ifc','web'));
INSERT INTO carbon.schema_migrations(version) VALUES(16) ON CONFLICT DO NOTHING;
COMMIT;
