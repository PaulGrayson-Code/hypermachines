#!/usr/bin/env python3
"""Refresh translations/*.po from the source, and compile them for the game.

    scripts/localize.py                    refresh the .po files
    scripts/localize.py --install PLUGIN   also put the compiled translations in that staged plugin (the build does this)

The English text lives in the C++ source, so en.po is output only: change English there. To add a language, copy
en.po to <code>.po (de, fr, pt-BR, zh-Hans...), empty or translate each msgstr, and run this. A string with no
translation shows in English, and a string whose English changed loses its translation until it is redone.
Needs the Unreal Engine CSS editor ($TOOLCHAINS/UnrealEngineCSS, or --engine), but not a built plugin.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
plugin_file = next(p for p in root.glob("*/*.uplugin") if p.stem == p.parent.name)
plugin = plugin_file.stem
toolchains = Path(os.environ.get("TOOLCHAINS", Path.home() / "development/satisfactory/.toolchains"))
parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("--engine", type=Path, default=toolchains / "UnrealEngineCSS")
parser.add_argument("--install", type=Path, metavar="PLUGIN")
args = parser.parse_args()
editor = args.engine / "Engine/Binaries" / ("Win64/UnrealEditor-Cmd.exe" if os.name == "nt" else "Linux/UnrealEditor-Cmd")

translations = root / "translations"
translations.mkdir(exist_ok=True)
languages = sorted({"en"} | {p.stem for p in translations.glob("*.po")})


def tidy(text):
    """Unreal's .po without what changes on every run: dates, line numbers and repeated keys."""
    text = text.replace("# Fill out your copyright notice in the Description page of Project Settings.\n", "")
    text = re.sub(r'^"(POT-Creation|PO-Revision)-Date:.*\n', "", text, flags=re.M)
    text = re.sub(r"^#\. (Key|SourceLocation):.*\n", "", text, flags=re.M)
    text = re.sub(r"^#: .*?([^/\\]+)\(\d+\)$", r"#: \1", text, flags=re.M)
    # Unreal's entry order changes between runs: keep the entries in key order, after the header.
    header, *entries = text.rstrip("\n").split("\n\n")
    entries.sort(key=lambda entry: re.search(r"^msgctxt .*", entry, flags=re.M).group())
    return "\n\n".join([header, *entries]) + text[len(text.rstrip("\n")):]


with tempfile.TemporaryDirectory(prefix="localize-") as scratch:
    work = Path(scratch)
    for language in languages:
        (work / language).mkdir()
        if language != "en":
            shutil.copy(translations / f"{language}.po", work / language / f"{plugin}.po")
    config = work / "gather.ini"
    config.write_text(f"""[CommonSettings]
SourcePath={work.as_posix()}
DestinationPath={work.as_posix()}
ManifestName={plugin}.manifest
ArchiveName={plugin}.archive
PortableObjectName={plugin}.po
ResourceName={plugin}.locres
NativeCulture=en
{chr(10).join("CulturesToGenerate=" + language for language in languages)}

[GatherTextStep0]
CommandletClass=GatherTextFromSource
SearchDirectoryPaths={(plugin_file.parent / "Source").as_posix()}
ExcludePathFilters=*/Tests/*
FileNameFilters=*.cpp
FileNameFilters=*.h
FileNameFilters=*.inl
ShouldGatherFromEditorOnlyData=false

[GatherTextStep1]
CommandletClass=GenerateGatherManifest

[GatherTextStep2]
CommandletClass=GenerateGatherArchive

[GatherTextStep3]
CommandletClass=InternationalizationExport
bImportLoc=true

[GatherTextStep4]
CommandletClass=InternationalizationExport
bExportLoc=true
ShouldPersistCommentsOnExport=true

[GatherTextStep5]
CommandletClass=GenerateTextLocalizationResource
bValidateFormatPatterns=true
bValidateSafeWhitespace=true
""", encoding="utf-8")
    # No project: it only reads text, so it neither needs the plugin built nor touches the shared Mods folder.
    # Its output goes to a file: helpers it leaves running would hold a pipe open, and this would wait on them forever.
    with open(work / "log.txt", "wb") as log:
        code = subprocess.run([editor, "-run=GatherText", f"-config={config}", "-unattended", "-nosplash", "-nullrhi", "-stdout"],
                              stdout=log, stderr=subprocess.STDOUT, timeout=600).returncode
    output = (work / "log.txt").read_text(encoding="utf-8", errors="replace").splitlines()
    # Conflicting keys and broken plural forms are only warnings to Unreal.
    problems = [line for line in output
                if re.search(r"Log(GatherText|GenerateGather|GenerateText|Internationalization|Loc|PortableObject|TextLoc)\w*: (Warning|Error):", line)]
    outputs = [work / f"{plugin}.locmeta"] + [work / language / f"{plugin}.{kind}" for language in languages for kind in ("po", "locres")]
    missing = [str(path.relative_to(work)) for path in outputs if not path.exists()]
    if code or problems or missing:
        print("\n".join(problems or output[-40:]), file=sys.stderr)
        sys.exit(f"Localization failed (exit {code}, missing {missing})")

    for language in languages:
        text = tidy((work / language / f"{plugin}.po").read_text(encoding="utf-8-sig"))
        target = translations / f"{language}.po"
        if not target.exists() or target.read_text(encoding="utf-8-sig") != text:
            target.write_text(text, encoding="utf-8", newline="\n")
            print(f"Updated {target.relative_to(root)}")
        done = 0
        entries = re.findall(r'^msgctxt (.*)\nmsgid (.*\n(?:".*"\n)*)msgstr (.*\n(?:".*"\n)*)', text, flags=re.M)
        for context, english, translated in entries:
            if translated.strip() == '""':
                continue
            done += 1
            # Unreal does not compare these, and a wrong one shows as a raw {3} in the game.
            if set(re.findall(r"{\w+}", english)) != set(re.findall(r"{\w+}", translated)):
                sys.exit(f"{target.relative_to(root)}: {context} must keep the placeholders of {english.strip()}")
        print(f"{plugin} {language}: {done}/{len(entries)} strings")

    if args.install:
        content = args.install / "Content/Localization" / plugin
        shutil.rmtree(content, ignore_errors=True)
        for path in outputs:
            if path.suffix != ".po":
                target = content / path.relative_to(work)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy(path, target)
