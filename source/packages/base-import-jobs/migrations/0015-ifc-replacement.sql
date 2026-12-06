-- Explicit owner migration; never executed by API/worker startup.
-- An explicit single-model-slot replacement is a new immutable import of the
-- same logical dataset family. The import PK, prepare-job uniqueness, source
-- ownership FKs and immutable intent/prepare/commit/receipt triggers remain.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,15);
DO $$
DECLARE constraint_name text;
BEGIN
 SELECT c.conname INTO constraint_name
 FROM pg_constraint c
 WHERE c.conrelid='carbon.base_import_intents'::regclass AND c.contype='u'
   AND c.conkey=ARRAY[
      (SELECT attnum FROM pg_attribute WHERE attrelid=c.conrelid AND attname='workspace_id'),
      (SELECT attnum FROM pg_attribute WHERE attrelid=c.conrelid AND attname='project_id'),
      (SELECT attnum FROM pg_attribute WHERE attrelid=c.conrelid AND attname='dataset_id')
   ]::smallint[];
 IF constraint_name IS NOT NULL THEN
   EXECUTE format('ALTER TABLE carbon.base_import_intents DROP CONSTRAINT %I',constraint_name);
 END IF;
END $$;
CREATE INDEX IF NOT EXISTS base_import_intents_dataset_lookup
 ON carbon.base_import_intents(workspace_id,project_id,dataset_id);
INSERT INTO carbon.schema_migrations(version) VALUES(15) ON CONFLICT DO NOTHING;
COMMIT;
