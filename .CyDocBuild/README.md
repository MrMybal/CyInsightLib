# Build the manual

The optional documentation toolchain uses the official CyDoc **0.2.0** archive,
pinned to `9837f815cdaa67e3206f68e15d04f4700f040dbf` of
[MrMybal/CyDoc](https://github.com/MrMybal/CyDoc). Archive/license checksums are
recorded in vendor/snapshot.json. They are checked before generation; the installed
package must also report 0.2.0. This toolchain is not part of the C++ runtime.

Requires Node.js 22+ and npm. From this directory:

```sh
npm ci --omit=peer --ignore-scripts
npm run build
```

Sources are in manual/en and manual/fr. Keep stable page/anchor IDs and complete
translations. assets must exist even for this text-only export. The output is
the complete ../Documentation folder, readable without a web server. The CLI
check command also writes this export. The generated manifest records hashes.
No source API bodies, build logs or internal verification notes belong in the
human content roots. Documentation/DocAI.md is separate from navigation/search.
