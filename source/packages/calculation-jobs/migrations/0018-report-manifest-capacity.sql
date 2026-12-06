-- Explicit existing database-owner operation on schema17; never API startup.
-- Only the bounded report manifest CHECK and migration row18 change. Runtime
-- capture/native gates, public requests, line limits, keys, roles and grants do not.
BEGIN;
SET LOCAL search_path=pg_catalog;
SELECT pg_advisory_xact_lock(1840911,18);
-- A bounded quiet window closes the preflight -> DDL job/backup race.
LOCK TABLE carbon.jobs,carbon.backup_fences IN SHARE MODE;
LOCK TABLE carbon.report_states,carbon.schema_migrations IN ACCESS EXCLUSIVE MODE;
DO $$
DECLARE latest integer; first_version integer; migration_count bigint; bound bigint;
BEGIN
 IF current_user IS DISTINCT FROM (SELECT pg_get_userbyid(datdba) FROM pg_database WHERE datname=current_database())
    OR session_user IS DISTINCT FROM current_user THEN
  RAISE EXCEPTION 'REPORT_MANIFEST_DATABASE_OWNER_REQUIRED';
 END IF;
 IF EXISTS(SELECT FROM carbon.jobs WHERE status NOT IN('succeeded','failed','cancelled')) THEN
  RAISE EXCEPTION 'REPORT_MANIFEST_NONTERMINAL_JOB';
 END IF;
 IF EXISTS(SELECT FROM carbon.backup_fences WHERE state='active') THEN
  RAISE EXCEPTION 'REPORT_MANIFEST_BACKUP_FENCE';
 END IF;
 SELECT max(version),min(version),count(*) INTO latest,first_version,migration_count
 FROM carbon.schema_migrations;
 IF first_version IS DISTINCT FROM 1 OR latest NOT IN(17,18) OR migration_count<>latest THEN
  RAISE EXCEPTION 'REPORT_MANIFEST_SCHEMA_PREDECESSOR_REQUIRED';
 END IF;
 bound:=CASE WHEN latest=17 THEN 16777216 ELSE 67108864 END;
 IF NOT EXISTS(SELECT 1 FROM pg_constraint WHERE conrelid='carbon.report_states'::regclass
   AND conname='report_states_manifest_length_check' AND contype='c' AND convalidated
   AND conislocal AND coninhcount=0 AND NOT connoinherit
   AND pg_get_expr(conbin,conrelid)=format('((manifest_length > 0) AND (manifest_length <= %s))',bound)) THEN
  RAISE EXCEPTION 'REPORT_MANIFEST_CONSTRAINT_DRIFT';
 END IF;
 IF latest=17 THEN
  ALTER TABLE carbon.report_states DROP CONSTRAINT report_states_manifest_length_check;
  ALTER TABLE carbon.report_states ADD CONSTRAINT report_states_manifest_length_check
   CHECK(manifest_length>0 AND manifest_length<=67108864);
  INSERT INTO carbon.schema_migrations(version) VALUES(18);
 END IF;
END $$;
COMMIT;
