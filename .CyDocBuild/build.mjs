// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
import { readFile, writeFile, copyFile, mkdir, readdir } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join, relative, sep } from 'node:path';
const base = dirname(fileURLToPath(import.meta.url));
const root = dirname(base);
const vendor = JSON.parse(await readFile(join(base,'vendor/snapshot.json'),'utf8'));
if (vendor.version !== '0.2.0') throw new Error('CyDoc 0.2.0 is required');
for (const name of ['cydoc-0.2.0.tgz','LICENSE']) {
    const hash = createHash('sha256').update(await readFile(join(base,'vendor',name))).digest('hex');
    if (hash !== vendor.sha256[name]) throw new Error('CyDoc archive/license checksum mismatch');
}
const pkg = JSON.parse(await readFile(join(base,'node_modules/cydoc/package.json'),'utf8'));
if (pkg.version !== '0.2.0') throw new Error('Install the pinned CyDoc 0.2.0 package');
execFileSync(process.execPath,[join(base,'node_modules/cydoc/tools/cli.mjs'),'check',join(base,'cydoc.config.json')],{cwd:root,stdio:'inherit'});
const out=join(root,'Documentation');
await mkdir(join(out,'DocData/licenses'),{recursive:true});
for (const [name,file] of [['cydoc','LICENSE'],['marked','LICENSE.md'],['prismjs','LICENSE'],['esbuild','LICENSE.md']]) {
    await copyFile(join(base,'node_modules',name,file),join(out,'DocData/licenses',name+'.txt'));
}
const sidecar=await readFile(join(base,'DocAI.md'),'utf8');
await writeFile(join(out,'DocAI.md'),sidecar);
const files={};
async function inventory(dir) {
    for (const entry of await readdir(dir,{withFileTypes:true})) {
        const path=join(dir,entry.name);
        if (entry.isDirectory()) await inventory(path);
        else files[relative(out,path).split(sep).join('/')]=createHash('sha256').update(await readFile(path)).digest('hex');
    }
}
await inventory(out);
delete files['DocData/export-sha256.json'];
await writeFile(join(out,'DocData/export-sha256.json'),JSON.stringify({generator:'CyDoc',version:'0.2.0',modules:[],files},null,2)+'\n');
console.log('CyInsightLib manual: CyDoc 0.2.0, complete English/French export');
