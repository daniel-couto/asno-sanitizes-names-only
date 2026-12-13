"""Generate the documented complete-profile JSON Schema from the compiled builtin profile."""
import argparse
import json
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
arguments = argparse.ArgumentParser()
arguments.add_argument('--binary', default=str(root / 'build/portable/asno.exe'))
options = arguments.parse_args()
profile = json.loads(subprocess.check_output([options.binary, 'profile', 'show'], encoding='utf-8'))


def schema(value):
    if isinstance(value, bool):
        return {'type': 'boolean'}
    if isinstance(value, int):
        return {'type': 'integer', 'minimum': 0}
    if isinstance(value, float):
        return {'type': 'number'}
    if isinstance(value, str):
        return {'type': 'string', 'maxLength': 4096}
    if isinstance(value, list):
        return {'type': 'array', 'items': schema(value[0]) if value else {'type': 'string'}, 'maxItems': 1000}
    return {'type': 'object', 'properties': {key: schema(item) for key, item in value.items()},
            'required': list(value), 'additionalProperties': False}


document = schema(profile)
document.update({'$schema': 'http://json-schema.org/draft-07/schema#',
                 '$id': 'https://asno.local/schemas/profile-v1.json',
                 'title': 'ASNO complete effective profile v1 — capabilities implemented in 0.3'})
document['properties']['schema_version'] = {'const': 1}
document['properties']['revision']['minimum'] = 1
for parent, field, values in [
    ('normalization', 'order_mode', ['manual', 'assisted']),
    ('normalization', 'extension_policy', ['preserve', 'preserve_lowercase', 'preserve_uppercase']),
    ('normalization', 'unknown_character_policy', ['preserve']),
    ('normalization', 'long_name_policy', ['block', 'truncate_graphemes']),
    ('execution', 'mode', ['preview_then_confirm']),
    ('duplicates', 'action', ['suggest', 'quarantine']),
    ('duplicates', 'scope', ['selected_tree', 'same_directory']),
    ('duplicates', 'keeper_policy', ['protected_then_preferred_root_then_stable_path', 'oldest_modified', 'newest_modified', 'shortest_path']),
    ('cleanup', 'match_target', ['original_filename']),
    ('cleanup', 'action', ['quarantine']),
    ('report', 'verbosity', ['summary', 'decisions', 'trace', 'diagnostic']),
    ('report', 'format', ['txt']),
]:
    document['properties'][parent]['properties'][field] = {'enum': values}
document['properties']['execution']['properties']['permanent_delete'] = {'const': False}
document['properties']['scope']['properties']['follow_reparse_points'] = {'const': False}
document['properties']['duplicates']['properties']['preferred_paths'] = {'type': 'array', 'maxItems': 100, 'items': {'type': 'string', 'minLength': 1, 'maxLength': 32768}}
for field in ['verify_byte_for_byte', 'require_metadata_compatibility']:
    document['properties']['duplicates']['properties'][field] = {'const': True}
document['properties']['similarity']['properties']['names']['properties']['comparison_target'] = {'enum': ['filename', 'stem', 'relative_path']}
document['properties']['similarity']['properties']['names']['properties']['threshold'] = {'type': 'number', 'minimum': 0, 'maximum': 1}
document['properties']['normalization']['properties']['explicit_order'] = {'type': 'array', 'maxItems': 64, 'items': {'type': 'string'}}
document['properties']['similarity']['properties']['content']['properties']['threshold'] = {'type': 'number', 'minimum': 0, 'maximum': 1}
document['properties']['similarity']['properties']['content']['properties']['comparators'] = {'type': 'array', 'maxItems': 1, 'items': {'const': 'utf8_line_jaccard_v1'}}
rule_specs = {
    'transliterate': {'mode': {'enum': ['latin_ascii', 'any_latin_ascii']}},
    'replace_regex': {'pattern': {'type': 'string', 'minLength': 1, 'maxLength': 4096},
                      'replacement': {'type': 'string', 'maxLength': 4096},
                      'case_sensitive': {'type': 'boolean'}, 'replace_all': {'type': 'boolean'},
                      'max_replacements': {'type': 'integer', 'minimum': 1, 'maximum': 1024}},
    'strip_diacritics': {'policy': {'enum': ['latin', 'all']}, 'preserve_cedilla': {'type': 'boolean'}},
    'lowercase': {'locale': {'const': 'invariant'}},
    'uppercase': {'locale': {'const': 'invariant'}},
    'punctuation': {'policy': {'const': 'pt-readable-v1'}},
    'collapse_whitespace': {}, 'trim_whitespace': {},
    'cedilla_to_c': {}, 'remove_whitespace': {},
    'underscores': {'action': {'enum': ['preserve', 'hyphen', 'space', 'remove']}},
    'special_characters': {'action': {'enum': ['preserve', 'remove', 'separator', 'space']},
                           'preserve': {'type': 'string', 'maxLength': 1024},
                           'separator': {'enum': ['-', '_']}},
    'non_ascii': {'action': {'enum': ['preserve', 'remove', 'separator']}, 'separator': {'enum': ['-', '_']}},
    'spaces_to_separator': {'separator': {'enum': ['-', '_']}},
    'collapse_separator': {'separator': {'enum': ['-', '_']}},
    'trim_separator': {'separator': {'enum': ['-', '_']}},
    'unify_separators': {'separator': {'enum': ['-', '_']}},
    'unicode_normalize': {'form': {'enum': ['NFC', 'NFD', 'NFKC', 'NFKD']}},
    'replace_literal': {'from': {'type': 'string', 'minLength': 1, 'maxLength': 1024},
                        'to': {'type': 'string', 'maxLength': 1024}},
}
variants = []
for name, params in rule_specs.items():
    variants.append({'type': 'object', 'required': ['id', 'params'], 'additionalProperties': False,
                     'properties': {'id': {'const': name}, 'key': {'type': 'string', 'minLength': 1, 'maxLength': 128},
                                    'enabled': {'type': 'boolean'}, 'params': {'type': 'object', 'properties': params,
                                                                          'additionalProperties': False}}})
document['properties']['normalization']['properties']['rules'] = {'type': 'array', 'maxItems': 64,
                                                                 'items': {'oneOf': variants}}
(root / 'schemas').mkdir(exist_ok=True)
(root / 'profiles/builtin').mkdir(parents=True, exist_ok=True)
(root / 'schemas/profile-v1.schema.json').write_text(json.dumps(document, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
(root / 'profiles/builtin/portugues-legivel.json').write_text(json.dumps(profile, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
print('Schema and builtin profile generated.')
