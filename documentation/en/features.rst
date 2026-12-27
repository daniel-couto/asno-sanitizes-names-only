Features and limits
===================

Naming profiles
---------------

Ordered rules support case conversion, accent removal, independent cedilla
handling, ICU transliteration, Unicode normalization, whitespace/underscore
handling, separators, literal replacement and bounded RE2 regex replacement.
Assisted mode supplies default ordering; explicit user order takes precedence.
Test combinations: an earlier rule may consume input a later rule would match.

Extension case changes do not convert formats. Transliteration is not
translation. NFKC/NFKD may remove meaningful typographic distinctions.

Duplicates and protection
-------------------------

Exact byte equality differs from similar text or names. Identical bytes produce
the same SHA-256 when fully read using the same algorithm. Different formats
may represent similar material while having different bytes and hashes.
Hash equality is a candidate signal followed by full comparison and metadata
checks; it is not the sole criterion for disposal.

Protected paths and substrings override cleanup rules. Lists match original
filenames, not text inside files. Hard links, alternate streams, security
metadata and changed files can prevent isolation even when primary data matches.
Distinct colliding files receive suffixes rather than being overwritten.
Approximate percentages describe a comparator, not certainty of equality.

Current bounds
--------------

* Up to 10,000 inventory entries and 32 MiB per plan.
* Review hashing budget of 8 GiB, plus additional full comparison reads.
* UTF-8 text comparison limited to 1 MiB per file and bounded total budgets.
* Partial coverage is reported; missing analysis does not prove no duplicates.
* No universal semantic comparator for images, books, archives or documents.
* No permanent deletion, automatic quarantine purge or background mutation.

Internationalization
--------------------

English and Brazilian Portuguese are presentation languages. Automatic Windows
language detection has an English fallback. Manual preference is separate from
profiles. User-authored names and descriptions stay unchanged. Unknown engine
diagnostics retain their original text instead of an invented interpretation.
Raw journal/TXT records keep the canonical engine language for audit consistency.
The optional legacy Win32 UI remains untranslated; the main WinUI package is
bilingual. System-owned controls can follow the Windows display language.
