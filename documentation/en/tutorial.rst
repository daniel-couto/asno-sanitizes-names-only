Tutorial
========

Before you start
----------------

Use Windows 11 x64 for the Store candidate. Choose a small folder containing
replaceable copies. Mutations require a local fixed NTFS volume. Network shares,
cloud placeholders, reparse points and case-sensitive folders are outside the
supported mutation scope. Keep an independent backup.

Choose your language
--------------------

Open **Language / Idioma**. Choose **Automatic (Windows)**, **English** or
**Português (Brasil)**, save, and reopen Asno. Automatic uses Portuguese for a
Portuguese Windows display language and English otherwise. This preference
does not change profiles, transformation order or filenames.

Select files and a profile
--------------------------

1. Choose **Add files** or **Add folder**.
2. Choose a profile. Inspect recursion, processing contents and whether to
   rename the selected folders themselves; these choices belong to the profile.
3. Choose **Configure profile** to adjust case, accents, cedilla, Unicode,
   spaces, underscores, separators and replacements.
4. In **Rules and order**, drag a rule by its left handle. Move buttons remain
   available for keyboard use.
5. Test an example and inspect every transformation. Save a revision or a new
   independent profile. Explorer favorites keep their referenced revisions
   until you update them.

.. figure:: ../images/02-configuracao.png
   :alt: Profile editor with normalization options and ordered rules, in Portuguese.

   Existing screenshot of the Portuguese interface. The equivalent English
   labels are described in this tutorial.

Preview and apply
-----------------

1. Choose **Generate preview**.
2. Review original and proposed names, actions and reasons. Double-click an
   item to inspect full paths, transformation steps and duplicate evidence.
3. Exclude items if needed, then regenerate the preview.
4. Choose **Apply plan** only after reviewing the entire scope.
5. Confirm the reviewed plan. Asno checks identities and collisions again;
   it will not overwrite a newly occupied destination.

.. figure:: ../images/01-previa.png
   :alt: Main window showing a preview of proposed filename changes, in Portuguese.

   Preview before applying. This screenshot shows Portuguese labels.

Cancellation requests a safe stopping point. Inspect **History and restore**
before retrying; do not assume every step was completed or reversed.

Review duplicate candidates
---------------------------

Enable **Analyze review groups**, generate a fresh preview and open
**Review groups**. Distinguish the following categories:

* **Exact duplicates:** bytes are compared. Hash equality alone does not
  authorize disposal; metadata and protection checks also apply.
* **Same name and extension, different contents:** preserve the files and
  review which versions you want to keep.
* **Same base name, different extensions:** possible alternative formats,
  not proof of equivalent content, such as PDF/EPUB or PNG/JPG.
* **Incomplete comparison:** equality has not been established.

Select explicitly which files to isolate. Leave at least one exact copy
unselected. **Prepare selected isolation** generates another preview without
moving files. Inspect destinations and every other action in that plan before
applying and confirming. Review folders are separated by operation, category
and group under ``.asno-quarantine`` on the source volume.

.. figure:: ../images/03-grupos-revisao.jpg
   :alt: Review groups dialog with artificial files and explicit checkboxes, in Portuguese.

   Review groups with artificial files. The screenshot uses Portuguese labels.

Isolation does not free disk space and can affect references from other apps.
There is no automatic purge or permanent-delete command.

Restore and reports
-------------------

Open **History and restore**, select an operation and choose **Review restore**.
Inspect the restore preview before confirming. New files at destination paths
are not overwritten. The journal distinguishes plans from recorded events;
it cannot replace a backup or recover physical disk loss.

Optional TXT reports are controlled by the profile. They can contain private
paths. Review and redact before sharing. The English history view retains the
original audit report alongside its summary.

Explorer and command line
-------------------------

Use **Explorer menu** to choose up to eight favorite profile revisions. Commands
open a preview for selected files or folders; they never silently apply changes.
Windows controls command placement and ordering.

The modern menu depends on a signed package installation. Portable classic
integration is per user and appears under **Show more options** on Windows 11.
Avoid enabling both installations if this creates duplicate entries.

CLI commands and JSON field identifiers remain stable. Run ``asno --help`` for
available commands. UI language does not rewrite CLI inputs, profile files,
journals or plan digests.
