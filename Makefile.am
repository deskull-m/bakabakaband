## Makefile.am -- Process this file with automake to process Makefile.in

AUTOMAKE_OPTIONS = foreign

visual_studio_files = \
	VisualStudio/.gitattributes \
	VisualStudio/Bakabakaband.sln \
	VisualStudio/Bakabakaband/Bakabakaband.Common.props \
	VisualStudio/Bakabakaband/Bakabakaband.Configuration.props \
	VisualStudio/Bakabakaband/Bakabakaband.vcxproj \
	VisualStudio/Bakabakaband/BakabakabandCore.vcxproj \
	VisualStudio/Bakabakaband/BakabakabandCore.vcxproj.filters \
	VisualStudio/Bakabakaband/BakabakabandTest.vcxproj \
	VisualStudio/Bakabakaband/BakabakabandTest.vcxproj.filters \
	VisualStudio/Bakabakaband/packages.config

schema_files = \
	schema/ArtifactDefinitions.schema.json \
	schema/BaseitemDefinitions.schema.json \
	schema/ClassMagicDefinitions.schema.json \
	schema/ClassSkillDefinitions.schema.json \
	schema/CreatureParty.schema.json \
	schema/DungeonDefinitions.schema.json \
	schema/EgoDefinitions.schema.json \
	schema/MonraceDefinitions.schema.json \
	schema/MonsterMessages.schema.json \
	schema/Quest.schema.json \
	schema/QuestPreferences.schema.json \
	schema/SpellDefinitions.schema.json \
	schema/TerrainDefinitions.schema.json \
	schema/TownDefinitionList.schema.json \
	schema/TownPreferences.schema.json \
	schema/VaultDefinitions.schema.json \
	schema/WildernessDefinition.schema.json

linux_packaging_files = \
	packaging/linux/README.md \
	packaging/linux/build-appimage.sh \
	packaging/linux/bakabakaband-launcher.sh \
	packaging/linux/bakabakaband-module.yml \
	packaging/linux/bakabakaband.desktop.in \
	packaging/linux/bakabakaband.metainfo.xml.in \
	packaging/linux/bakabakaband.png \
	packaging/linux/install-tree.sh \
	packaging/linux/io.github.sikabane_works.Bakabakaband.yml \
	packaging/linux/io.github.sikabane_works.BakabakabandEn.yml

EXTRA_DIST = \
	lib/edit/ClassMagicDefinitions.md \
	lib/edit/ClassSkillDefinitions.md \
	lib/edit/VaultDefinitions.md \
	CLAUDE.md \
	autopick.txt \
	autopick_eng.txt \
	bootstrap \
	readme.md \
	readme_angband \
	readme-eng.md \
	THIRD-PARTY-NOTICES.txt \
	hengband.spec \
	$(linux_packaging_files) \
	tools/bot/hbctl.py \
	tools/bot/README.md \
	tools/release/Build-Windows-Release-Package.ps1 \
	tools/tests/main-window-wipe-probe.cpp \
	tools/verify-class-skill-migration.py \
	$(visual_studio_files) \
	$(schema_files)

SUBDIRS = src lib
