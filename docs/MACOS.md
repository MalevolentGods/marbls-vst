# MARBLS VST3 for Apple Silicon

Requires macOS 26 or later and an arm64 VST3 host. This build is ad hoc
signed and has no Apple notarization. If macOS blocks it, leave security
settings in place and report the message along with the release tag.

1. Quit your host and back up any existing MARBLS or MalevolentMucs VST3
   outside all plug-in folders. They share an identity. Keep only one installed.
2. In Finder, choose Go to Folder and enter `~/Library/Audio/Plug-Ins/VST3/`.
   Copy the entire MARBLS.vst3 bundle there.
3. Restart Live, enable VST3 system folders and rescan if necessary.
   Add MARBLS to a MIDI track in a new Set, import a sample and start playback.

Keep original recordings and test with copies of projects. To roll back,
quit Live, remove the new bundle and restore your backup.

See LICENSE and licenses/THIRD_PARTY_NOTICES.md. The matching source archive,
build manifests and SHA-256 checksums are attached to the same GitHub release.
