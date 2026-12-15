"""Behavioral tests use only uniquely created fixture directories under build/test-fixtures."""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import unittest
import uuid

ARGUMENTS = argparse.ArgumentParser()
ARGUMENTS.add_argument('--binary', required=True)
ARGUMENTS.add_argument('--fault-binary', required=True)
OPTIONS, REMAINING = ARGUMENTS.parse_known_args()
BINARY = Path(OPTIONS.binary).resolve()
FAULT_BINARY = Path(OPTIONS.fault_binary).resolve()
FIXTURES = Path(__file__).resolve().parents[1] / 'build' / 'test-fixtures'


class Behavior(unittest.TestCase):
    def setUp(self):
        self.base = FIXTURES / str(uuid.uuid4())
        self.base.mkdir(parents=True)
        (self.base / 'ASNO_TEST_FIXTURE').write_text('Disposable test data only.', encoding='utf-8')
        self.root = self.base / 'input'
        self.root.mkdir()
        self.state = self.base / 'state'
        self.counter = 0
        self.profile = self.command('profile', 'show')
        self.profile['report']['enabled'] = False

    def command(self, *args, expected=0, binary=BINARY, env=None):
        process = subprocess.run([str(binary), *map(str, args), '--state', str(self.state)],
                                 text=True, encoding='utf-8', capture_output=True, env=env, timeout=40)
        self.assertEqual(process.returncode, expected, process.stdout + process.stderr)
        if expected:
            return process
        return json.loads(process.stdout)

    def config(self):
        self.counter += 1
        output = self.base / f'profile-{self.counter}.json'
        output.write_text(json.dumps(self.profile, ensure_ascii=False), encoding='utf-8')
        return output

    def write(self, name, data=b'same-content'):
        output = self.root / name
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_bytes(data)
        return output

    def plan(self, selection=None, review=False, isolate=None, expected=0):
        self.counter += 1
        selection_file = self.base / f'selection-{self.counter}.json'
        selection_file.write_text(json.dumps({'paths': [str(p) for p in (selection or [self.root])]}), encoding='utf-8')
        output = self.base / f'plan-{self.counter}.json'
        extra = ['--review-analysis'] if review else []
        if isolate is not None:
            request = self.base / f'review-{self.counter}.json'
            request.write_text(json.dumps([str(p) for p in isolate]), encoding='utf-8')
            extra += ['--review-file', request]
        result = self.command('plan', '--profile', self.config(), '--selection-file', selection_file, '--output', output, *extra, expected=expected)
        if expected:
            return result
        return output, json.loads(output.read_text(encoding='utf-8'))

    def apply(self, plan, **options):
        output, data = plan
        return self.command('apply', '--plan', output, '--approve-plan', data['digest'], **options)

    def test_golden_names(self):
        for source, target in [('  AÇÃO  -  Final!!.PDF', 'acao-final.pdf'), ('São   João.txt', 'sao-joao.txt'),
                               ('Foto - Praia.JPG', 'foto-praia.jpg'), ('Livro 01.epub', 'livro-01.epub')]:
            with self.subTest(source=source):
                self.assertEqual(self.command('normalize', '--name', source)['name'], target)

    def test_manual_order_is_preserved(self):
        self.profile['normalization']['rules'] = [
            {'id': 'lowercase', 'params': {}}, {'id': 'spaces_to_separator', 'params': {'separator': '-'}},
            {'id': 'collapse_whitespace', 'params': {}}]
        self.assertEqual(self.command('normalize', '--name', 'A   B.txt', '--profile', self.config())['name'], 'a---b.txt')

    def test_accent_forms_and_non_latin(self):
        for name in ['AÇÃO.txt', 'AÇÃO.txt']:
            self.assertEqual(self.command('normalize', '--name', name)['name'], 'acao.txt')
        self.assertEqual(self.command('normalize', '--name', '日本語.txt')['name'], '日本語.txt')

    def test_reserved_name_and_empty_stem(self):
        self.assertEqual(self.command('normalize', '--name', 'CON.txt')['name'], 'arquivo-con.txt')
        self.assertTrue(self.command('normalize', '--name', '!!!')['name'].startswith('arquivo-'))

    def test_compound_extension(self):
        self.assertEqual(self.command('normalize', '--name', 'AÇÃO.TAR.GZ')['name'], 'acao.tar.gz')

    def test_plan_does_not_mutate(self):
        original = self.write('AÇÃO.txt')
        _, data = self.plan()
        self.assertTrue(original.exists())
        self.assertFalse((self.root / 'acao.txt').exists())
        self.assertEqual(data['entries'][0]['action'], 'rename')
        self.assertFalse((self.root / '.asno-quarantine').exists())

    def test_apply_and_recover_files_and_nested_directories(self):
        self.write('PASTA/Outra PASTA/AÇÃO.TXT', b'payload')
        plan = self.plan()
        self.apply(plan)
        normalized = self.root / 'pasta' / 'outra-pasta' / 'acao.txt'
        self.assertEqual(normalized.read_bytes(), b'payload')
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertEqual((self.root / 'PASTA' / 'Outra PASTA' / 'AÇÃO.TXT').read_bytes(), b'payload')

    def test_no_overwrite_of_unselected_item(self):
        selected = self.write('AÇÃO.txt', b'one')
        occupant = self.write('acao.txt', b'two')
        plan = self.plan([selected])
        self.apply(plan)
        self.assertEqual(occupant.read_bytes(), b'two')
        self.assertEqual(len(list(self.root.glob('acao-h-*.txt'))), 1)

    def test_name_collision_preserves_different_content(self):
        self.write('AÇÃO.txt', b'one')
        self.write('AÇAO.TXT', b'two')
        plan = self.plan()
        self.apply(plan)
        self.assertEqual(sorted(p.read_bytes() for p in self.root.iterdir()), [b'one', b'two'])

    def test_collision_suffix_is_idempotent(self):
        self.write('AÇÃO.txt', b'one')
        self.write('AÇAO.TXT', b'two')
        self.apply(self.plan())
        _, data = self.plan()
        self.assertEqual(len(data['steps']), 0)

    def test_new_occupant_invalidates_destination_without_overwrite(self):
        self.write('AÇÃO.txt', b'original')
        plan = self.plan()
        occupant = self.write('acao.txt', b'new')
        self.apply(plan, expected=4)
        self.assertEqual(occupant.read_bytes(), b'new')
        self.assertEqual((self.root / 'AÇÃO.txt').read_bytes(), b'original')

    def test_changed_content_invalidates_plan(self):
        file = self.write('AÇÃO.txt')
        plan = self.plan()
        file.write_bytes(b'changed-data')
        self.apply(plan, expected=4)
        self.assertTrue(file.exists())

    def test_plan_tampering_is_rejected(self):
        self.write('AÇÃO.txt')
        plan = self.plan()
        plan[1]['entries'][0]['name'] = 'hacked.txt'
        plan[0].write_text(json.dumps(plan[1]), encoding='utf-8')
        self.apply(plan, expected=5)
        self.assertTrue((self.root / 'AÇÃO.txt').exists())

    def test_replaying_completed_plan_is_rejected(self):
        self.write('AÇÃO.txt')
        plan = self.plan()
        self.apply(plan)
        self.apply(plan, expected=5)

    def test_exact_duplicates_are_quarantined_and_restorable(self):
        self.write('A.txt')
        self.write('B.txt')
        self.profile['duplicates'].update(enabled=True, action='quarantine')
        plan = self.plan()
        self.assertEqual(sum(e['action'] == 'quarantine' for e in plan[1]['entries']), 1)
        self.apply(plan)
        self.assertEqual(len(list(self.root.glob('*.txt'))), 1)
        self.assertEqual(len(list(self.root.glob('.asno-quarantine/*/*-B.txt'))), 1)
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertEqual((self.root / 'A.txt').read_bytes(), b'same-content')
        self.assertEqual((self.root / 'B.txt').read_bytes(), b'same-content')

    def test_different_extensions_require_opt_in(self):
        self.write('A.txt')
        self.write('B.pdf')
        self.profile['duplicates'].update(enabled=True, action='quarantine')
        self.assertEqual(len(self.plan()[1]['duplicates']), 0)
        self.profile['duplicates']['include_different_extensions'] = True
        self.assertEqual(len(self.plan()[1]['duplicates']), 1)

    def test_same_size_different_bytes_not_duplicates(self):
        self.write('A.txt', b'abc123')
        self.write('B.txt', b'abc456')
        self.profile['duplicates'].update(enabled=True, action='quarantine')
        self.assertEqual(len(self.plan()[1]['duplicates']), 0)

    def test_protection_overrides_cleanup(self):
        self.write('rascunho.tmp')
        self.write('rascunho-guardar.tmp')
        self.profile['cleanup'].update(enabled=True, unwanted_substrings=['rascunho'], protected_substrings=['guardar'])
        plan = self.plan()
        actions = {Path(e['source']).name: e['action'] for e in plan[1]['entries']}
        self.assertEqual(actions['rascunho.tmp'], 'quarantine')
        self.assertNotEqual(actions['rascunho-guardar.tmp'], 'quarantine')
        self.apply(plan)
        self.assertTrue((self.root / 'rascunho-guardar.tmp').exists())

    def test_no_recursion_does_not_visit_grandchildren(self):
        self.write('PASTA/AÇÃO.txt')
        self.profile['scope']['recursive'] = False
        plan = self.plan()
        self.assertEqual(len(plan[1]['entries']), 1)
        self.assertTrue(plan[1]['entries'][0]['directory'])

    def test_selected_root_can_be_renamed(self):
        renamed_root = self.base / 'RAIZ TESTE'
        self.root.rename(renamed_root)
        self.root = renamed_root
        self.write('AÇÃO.txt')
        self.profile['scope']['rename_selected_directories'] = True
        plan = self.plan()
        self.apply(plan)
        self.assertTrue((self.base / 'raiz-teste' / 'acao.txt').exists())
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertTrue((renamed_root / 'AÇÃO.txt').exists())

    def test_ads_prevents_automatic_deduplication(self):
        self.write('A.txt')
        file = self.write('B.txt')
        Path(str(file) + ':metadata').write_bytes(b'important')
        self.profile['duplicates'].update(enabled=True, action='quarantine')
        plan = self.plan()
        self.assertFalse(plan[1]['duplicates'][0]['compatible'])
        self.assertFalse(any(e['action'] == 'quarantine' for e in plan[1]['entries']))

    def test_hardlinks_are_not_counted_as_independent_duplicates(self):
        file = self.write('A.txt')
        os.link(file, self.root / 'B.txt')
        self.profile['duplicates'].update(enabled=True, action='quarantine')
        self.assertFalse(self.plan()[1]['duplicates'][0]['compatible'])

    def test_sequence_similarity_is_review_only(self):
        self.write('Livro 01.epub', b'volume1')
        self.write('Livro 02.epub', b'volume2')
        self.profile['similarity']['names'].update(enabled=True, threshold=0.8)
        plan = self.plan()
        self.assertTrue(plan[1]['similarities'][0]['possible_sequence'])
        self.assertEqual(plan[1]['similarities'][0]['action'], 'review_only')

    def test_unknown_fields_and_unsafe_capabilities_rejected(self):
        self.profile['execution']['permanent_delete'] = True
        self.command('profile', 'validate', self.config(), expected=5)
        self.profile['execution']['permanent_delete'] = False
        self.profile['execution']['run_command'] = 'malicious'
        self.command('profile', 'validate', self.config(), expected=2)

    def test_no_shell_interpretation_of_names(self):
        source = self.write('AÇÃO & $() ; [1].TXT', b'not a command')
        plan = self.plan([source])
        self.apply(plan)
        file = next(self.root.iterdir())
        self.assertEqual(file.read_bytes(), b'not a command')

    def test_recovery_never_overwrites_new_original(self):
        self.write('AÇÃO.txt', b'original')
        plan = self.plan()
        self.apply(plan)
        self.write('AÇÃO.txt', b'new')
        self.command('recover', '--operation', plan[1]['id'], '--apply', expected=5)
        self.assertEqual((self.root / 'AÇÃO.txt').read_bytes(), b'new')
        self.assertEqual((self.root / 'acao.txt').read_bytes(), b'original')

    def test_crash_between_native_mutation_and_journal_commit(self):
        self.write('AÇÃO.txt', b'important')
        plan = self.plan()
        environment = os.environ.copy()
        environment['ASNO_TEST_CRASH_AFTER_MUTATION'] = '1'
        self.apply(plan, binary=FAULT_BINARY, env=environment, expected=91)
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertEqual((self.root / 'AÇÃO.txt').read_bytes(), b'important')

    def test_report_distinguishes_plan_from_events(self):
        self.write('AÇÃO.txt')
        plan = self.plan()
        result = self.apply(plan)
        report = Path(result['reports'][0]).read_text(encoding='utf-8')
        self.assertIn('PLANEJADO', report)
        self.assertIn('EVENTOS EFETIVAMENTE REGISTRADOS', report)

    def test_profile_library_preserves_revisions(self):
        self.profile['id'] = 'test-library'
        self.command('profile', 'import', self.config())
        self.assertTrue(any(p['id'] == 'test-library' for p in self.command('profile', 'list')))
        self.profile['name'] = 'different-content-same-revision'
        self.command('profile', 'import', self.config(), expected=5)
        self.profile['revision'] += 1
        self.command('profile', 'import', self.config())
        self.assertEqual(self.command('normalize', '--name', 'AÇÃO.txt', '--profile', 'test-library@2')['name'], 'acao.txt')

    def test_two_phase_execution_supports_swapping_names(self):
        self.write('a.txt', b'A')
        self.write('b.txt', b'B')
        self.profile['normalization']['rules'] = [
            {'id': 'replace_literal', 'params': {'from': 'a', 'to': '__swap__'}},
            {'id': 'replace_literal', 'params': {'from': 'b', 'to': 'a'}},
            {'id': 'replace_literal', 'params': {'from': '__swap__', 'to': 'b'}}]
        plan = self.plan()
        self.apply(plan)
        self.assertEqual((self.root / 'a.txt').read_bytes(), b'B')
        self.assertEqual((self.root / 'b.txt').read_bytes(), b'A')
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertEqual((self.root / 'a.txt').read_bytes(), b'A')

    def test_case_only_rename_and_recovery(self):
        self.write('ABC.txt')
        plan = self.plan()
        self.apply(plan)
        self.assertEqual(next(self.root.iterdir()).name, 'abc.txt')
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertEqual(next(self.root.iterdir()).name, 'ABC.txt')

    def test_report_artifact_is_not_quarantined_on_later_scan(self):
        self.write('AÇÃO.txt')
        self.profile['report']['enabled'] = True
        result = self.apply(self.plan())
        external_report = next(Path(p) for p in result['reports'] if Path(p).parent == self.root)
        self.profile['cleanup'].update(enabled=True, unwanted_extensions=['.txt'])
        plan = self.plan()
        self.assertNotIn(str(external_report), [p['source'] for p in plan[1]['entries']])
        self.assertTrue(external_report.exists())

    def test_same_stem_cross_extension_analysis_is_separate_from_deletion(self):
        self.write('same.txt')
        self.write('same.pdf')
        self.profile['conflicts']['same_stem_different_extensions'] = True
        plan = self.plan()
        self.assertEqual(len(plan[1]['duplicates']), 1)
        self.assertFalse(any(e['action'] == 'quarantine' for e in plan[1]['entries']))

    def test_content_similarity_is_explicit_and_never_deletes(self):
        self.write('a.txt', b'one\ntwo\nthree\n')
        self.write('b.txt', b'three\r\ntwo\r\none\r\n')
        self.profile['similarity']['content'].update(enabled=True, comparators=['utf8_line_jaccard_v1'])
        plan = self.plan()
        self.assertEqual(plan[1]['content_similarities'][0]['score'], 1)
        self.assertFalse(plan[1]['content_similarities'][0]['proves_exact_bytes'])
        self.assertFalse(any(e['action'] == 'quarantine' for e in plan[1]['entries']))

    def test_duplicate_analysis_compares_individually_selected_files(self):
        left = self.write('copia-a.txt')
        right = self.write('copia-b.txt')
        self.profile['duplicates']['enabled'] = True
        plan = self.plan([left, right])
        self.assertEqual(len(plan[1]['duplicates']), 1)
        self.assertEqual(plan[1]['duplicates'][0]['compatible'], True)

    def test_duplicate_scope_distinguishes_directory_from_tree(self):
        self.write('a/copia.txt')
        self.write('b/copia.txt')
        self.profile['duplicates'].update(enabled=True, scope='same_directory')
        self.assertEqual(self.plan()[1]['duplicates'], [])
        self.profile['duplicates']['scope'] = 'selected_tree'
        self.assertEqual(len(self.plan()[1]['duplicates']), 1)

    def test_separate_selected_roots_require_explicit_combination(self):
        self.write('a/copia.txt')
        self.write('b/copia.txt')
        self.profile['duplicates']['enabled'] = True
        selection = [self.root / 'a', self.root / 'b']
        self.assertEqual(self.plan(selection)[1]['duplicates'], [])
        self.profile['scope']['combine_selected_roots'] = True
        self.assertEqual(len(self.plan(selection)[1]['duplicates']), 1)

    def test_duplicate_keeper_uses_requested_modification_date(self):
        older = self.write('a.txt')
        newer = self.write('b.txt')
        os.utime(older, (1600000000, 1600000000))
        os.utime(newer, (1700000000, 1700000000))
        for policy, expected in [('oldest_modified', older), ('newest_modified', newer)]:
            with self.subTest(policy=policy):
                self.profile['duplicates'].update(enabled=True, keeper_policy=policy)
                self.assertEqual(self.plan()[1]['duplicates'][0]['keeper'], str(expected))

    def test_preferred_path_and_protection_precede_keeper_policy(self):
        protected = self.write('a/protegido.txt')
        preferred = self.write('b/arquivo.txt')
        self.profile['duplicates'].update(enabled=True, preferred_paths=[str(preferred.parent)])
        self.assertEqual(self.plan()[1]['duplicates'][0]['keeper'], str(preferred))
        self.profile['cleanup']['protected_substrings'] = ['protegido']
        self.assertEqual(self.plan()[1]['duplicates'][0]['keeper'], str(protected))

    def test_cross_extension_duplicates_need_separate_quarantine_option(self):
        self.write('copia.txt')
        self.write('copia.pdf')
        self.profile['conflicts']['same_stem_different_extensions'] = True
        self.profile['duplicates'].update(enabled=True, action='quarantine')
        self.assertFalse(any(e['action'] == 'quarantine' for e in self.plan()[1]['entries']))
        self.profile['duplicates']['include_different_extensions'] = True
        self.assertEqual(sum(e['action'] == 'quarantine' for e in self.plan()[1]['entries']), 1)

    def test_collision_similarity_suffix_has_reproducible_reference(self):
        self.write('AÇÃO.txt', b'one\nsame\n')
        self.write('AÇAO.TXT', b'two\nsame\n')
        self.profile['similarity']['content'].update(enabled=True, comparators=['utf8_line_jaccard_v1'], threshold=0.99)
        self.profile['conflicts']['suffix']['append_similarity'] = True
        plan = self.plan()
        suffixed = [e for e in plan[1]['entries'] if 'similarity_suffix_evidence' in e]
        self.assertEqual(len(suffixed), 1)
        self.assertIn('-sim-33p', suffixed[0]['name'])
        self.assertAlmostEqual(suffixed[0]['similarity_suffix_evidence']['score'], 1 / 3)
        self.assertNotEqual(suffixed[0]['source'], suffixed[0]['similarity_suffix_evidence']['reference'])
        self.apply(plan)
        self.assertTrue(all(e['action'] == 'keep' for e in self.plan()[1]['entries']))

    def test_collision_without_comparator_never_invents_percentage(self):
        self.write('AÇÃO.bin', b'\xff\x00a')
        self.write('AÇAO.BIN', b'\xfe\x00b')
        self.profile['similarity']['content'].update(enabled=True, comparators=['utf8_line_jaccard_v1'])
        self.profile['conflicts']['suffix']['append_similarity'] = True
        plan = self.plan()[1]
        self.assertTrue(any('Percentual no nome omitido' in w['reason'] for w in plan['warnings']))
        self.assertFalse(any('-sim-' in e['name'] for e in plan['entries']))

    def test_name_similarity_can_compare_stems_across_extensions(self):
        self.write('livro.txt', b'one')
        self.write('livro.pdf', b'two')
        self.profile['similarity']['names'].update(enabled=True, threshold=1.0, comparison_target='filename')
        self.assertEqual(self.plan()[1]['similarities'], [])
        self.profile['similarity']['names']['comparison_target'] = 'stem'
        scores = self.plan()[1]['similarities']
        self.assertEqual(len(scores), 1)
        self.assertEqual(scores[0]['score'], 1)

    def test_underscore_rule_and_separator_cleanup_are_persisted(self):
        self.write('AÇÃO___ -  Final!!.TXT')
        rules = self.profile['normalization']['rules']
        rules.insert(3, {'id': 'underscores', 'params': {'action': 'hyphen'}})
        plan = self.plan()
        self.assertEqual(plan[1]['entries'][0]['name'], 'acao-final.txt')
        self.apply(plan)
        self.assertTrue((self.root / 'acao-final.txt').is_file())

    def test_overlapping_selections_do_not_duplicate_entries(self):
        file = self.write('AÇÃO.txt')
        self.write('OUTRO.txt', b'other')
        plan = self.plan([self.root, file])
        self.assertEqual(len(plan[1]['entries']), 2)

    def test_junction_is_skipped_without_touching_external_tree(self):
        import _winapi
        if not hasattr(_winapi, 'CreateJunction'):
            self.skipTest('Junction helper unavailable')
        outside = self.base / 'outside'
        outside.mkdir()
        target = outside / 'AÇÃO.txt'
        target.write_bytes(b'external')
        _winapi.CreateJunction(str(outside), str(self.root / 'LINK'))
        plan = self.plan()
        self.apply(plan)
        self.assertEqual(target.read_bytes(), b'external')
        self.assertFalse((outside / 'acao.txt').exists())

    def test_nul_path_is_rejected_without_opening_truncated_target(self):
        file = self.write('AÇÃO.txt')
        selection = self.base / 'hostile-selection.json'
        selection.write_text(json.dumps({'paths': [str(file) + '\u0000misleading']}), encoding='utf-8')
        self.command('plan', '--selection-file', selection, '--output', self.base / 'hostile-plan.json', expected=5)
        self.assertTrue(file.exists())

    def test_pending_recovery_blocks_new_plans_in_same_journal(self):
        self.write('AÇÃO.txt')
        plan = self.plan()
        environment = os.environ.copy()
        environment['ASNO_TEST_CRASH_AFTER_MUTATION'] = '1'
        self.apply(plan, binary=FAULT_BINARY, env=environment, expected=91)
        selection = next(self.base.glob('selection-*.json'))
        self.command('plan', '--selection-file', selection, '--output', self.base / 'second.json', expected=5)
        self.command('recover', '--operation', plan[1]['id'], '--apply')

    def test_crashes_after_each_step_of_nested_rename_are_recoverable(self):
        for limit in range(1, 5):
            with self.subTest(step=limit):
                case = self.root / f'case-{limit}'
                source = self.write(f'case-{limit}/DIR/AÇÃO.txt', b'recover-every-step')
                plan = self.plan([case])
                self.assertEqual(len(plan[1]['steps']), 4)
                environment = os.environ.copy()
                environment['ASNO_TEST_CRASH_AFTER_MUTATION'] = str(limit)
                self.apply(plan, binary=FAULT_BINARY, env=environment, expected=91)
                self.command('recover', '--operation', plan[1]['id'], '--apply')
                self.assertEqual(source.read_bytes(), b'recover-every-step')

    def test_recovery_itself_can_be_interrupted_and_resumed(self):
        source = self.write('DIR/AÇÃO.txt')
        plan = self.plan()
        self.apply(plan)
        environment = os.environ.copy()
        environment['ASNO_TEST_CRASH_AFTER_MUTATION'] = '1'
        self.command('recover', '--operation', plan[1]['id'], '--apply', binary=FAULT_BINARY, env=environment, expected=91)
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertTrue(source.exists())


    def test_review_groups_do_not_mutate_or_auto_isolate(self):
        a = self.write('one/Copy.txt', b'identical')
        b = self.write('two/Other.bin', b'identical')
        self.write('one/Book.pdf', b'pdf')
        self.write('two/Book.epub', b'ebook')
        self.write('two/Book.pdf', b'different pdf')
        _, plan = self.plan(review=True)
        kinds = {group['kind'] for group in plan['review_groups']}
        self.assertTrue({'exact', 'same_name_different_content', 'different_formats'} <= kinds)
        self.assertTrue(a.exists() and b.exists())
        self.assertFalse(any(e['action'] == 'quarantine' for e in plan['entries']))

    def test_review_exact_isolation_and_restore(self):
        self.write('a.txt')
        self.write('b.txt')
        group = next(g for g in self.plan(review=True)[1]['review_groups'] if g['kind'] == 'exact')
        candidate = Path(next(m['source'] for m in group['members'] if m['source'] != group['keeper']))
        plan = self.plan(review=True, isolate=[candidate])
        entry = next(e for e in plan[1]['entries'] if e['source'] == str(candidate))
        self.assertEqual(entry['review_kind'], 'exact')
        self.assertIn('revisao', entry['quarantine_path'])
        self.apply(plan)
        self.assertFalse(candidate.exists())
        self.assertTrue(Path(group['keeper']).exists())
        self.assertEqual(Path(entry['quarantine_path']).read_bytes(), b'same-content')
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertTrue(candidate.exists())

    def test_review_cannot_isolate_all_exact_copies(self):
        self.write('a.txt')
        self.write('b.txt')
        group = self.plan(review=True)[1]['review_groups'][0]
        self.plan(review=True, isolate=[m['source'] for m in group['members']], expected=5)

    def test_review_user_can_choose_the_copy_to_keep(self):
        self.write('a.txt')
        self.write('b.txt')
        group = self.plan(review=True)[1]['review_groups'][0]
        selected = group['keeper']
        plan = self.plan(review=True, isolate=[selected])
        new_group = plan[1]['review_groups'][0]
        self.assertNotEqual(new_group['keeper'], selected)
        self.apply(plan)
        self.assertTrue(Path(new_group['keeper']).exists())
        self.assertFalse(Path(selected).exists())
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertTrue(Path(selected).exists())

    def test_review_exact_metadata_difference_blocks_isolation(self):
        a = self.write('a.txt')
        b = self.write('b.txt')
        Path(str(b) + ':private').write_bytes(b'additional stream')
        group = self.plan(review=True)[1]['review_groups'][0]
        self.assertEqual(group['kind'], 'exact')
        self.plan(review=True, isolate=[b], expected=5)
        self.assertEqual(a.read_bytes(), b.read_bytes())
        self.assertTrue(Path(str(b) + ':private').exists())

    def test_review_name_collision_isolation_keeps_both_contents(self):
        a = self.write('one/book.pdf', b'first')
        b = self.write('two/book.pdf', b'second version')
        plan = self.plan(review=True, isolate=[a, b])
        self.assertEqual(sum(e.get('review_kind') == 'same_name_different_content' for e in plan[1]['entries']), 2)
        self.apply(plan)
        self.assertEqual(sorted(p.read_bytes() for p in self.root.glob('.asno-quarantine/**/????????????????-book.pdf')), [b'first', b'second version'])
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertEqual(a.read_bytes(), b'first')
        self.assertEqual(b.read_bytes(), b'second version')

    def test_review_different_formats_require_explicit_selection(self):
        a = self.write('book.pdf', b'pdf bytes')
        b = self.write('book.epub', b'epub bytes')
        plan = self.plan(review=True, isolate=[b])
        self.apply(plan)
        self.assertEqual(a.read_bytes(), b'pdf bytes')
        self.assertFalse(b.exists())
        self.command('recover', '--operation', plan[1]['id'], '--apply')
        self.assertEqual(b.read_bytes(), b'epub bytes')

    def test_review_rejects_outside_and_missing_analysis(self):
        a = self.write('book.pdf')
        outside = self.base / 'outside.pdf'
        outside.write_bytes(b'safe')
        self.plan(review=True, isolate=[outside], expected=2)
        self.plan(isolate=[a], expected=2)
        self.assertEqual(outside.read_bytes(), b'safe')

    def test_review_protected_file_cannot_be_isolated(self):
        a = self.write('one/keep.pdf', b'a')
        self.write('two/keep.pdf', b'bbb')
        self.profile['cleanup']['protected_substrings'] = ['keep']
        self.plan(review=True, isolate=[a], expected=5)
        self.assertTrue(a.exists())

    def test_review_stale_file_aborts_before_mutations(self):
        a = self.write('book.pdf', b'aaa')
        self.write('book.epub', b'bbb')
        plan = self.plan(review=True, isolate=[a])
        a.write_bytes(b'changed')
        self.apply(plan, expected=4)
        self.assertTrue(a.exists())
        self.assertFalse((self.root / '.asno-quarantine').exists())

    def test_review_scope_respects_separate_selected_roots(self):
        a = self.write('one/book.pdf', b'a')
        b = self.write('two/book.pdf', b'bb')
        self.assertEqual(self.plan(selection=[a.parent,b.parent], review=True)[1]['review_groups'], [])
        self.profile['scope']['combine_selected_roots'] = True
        self.assertEqual(len(self.plan(selection=[a.parent,b.parent], review=True)[1]['review_groups']), 1)


if __name__ == '__main__':
    unittest.main(argv=[sys.argv[0], *REMAINING], verbosity=2)
