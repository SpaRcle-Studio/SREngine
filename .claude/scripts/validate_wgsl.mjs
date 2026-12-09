//
// Created by Monika on 09.12.2026.
//
// Validates WGSL modules with Tint (Dawn node bindings, npm package "webgpu").
// Usage: node validate_wgsl.mjs <node_modules directory> <file.wgsl>...
// Prints "OK <file>" or "FAIL <file>" followed by "  <line>:<column> <message>" lines; exit code 1 on any failure.

import path from 'node:path';
import fs from 'node:fs';
import { pathToFileURL } from 'node:url';

const [modulesDirectory, ...files] = process.argv.slice(2);

const { create, globals } = await import(pathToFileURL(path.join(modulesDirectory, 'webgpu', 'index.js')).href);
Object.assign(globalThis, globals);

// The GPU instance must stay referenced: Dawn crashes when it is garbage collected while the device is alive.
const gpu = create([]);
const adapter = await gpu.requestAdapter();
if (!adapter) {
    console.error('validate_wgsl : no WebGPU adapter');
    process.exit(2);
}
const device = await adapter.requestDevice();

let failed = 0;
for (const file of files) {
    const code = fs.readFileSync(file, 'utf8');
    device.pushErrorScope('validation');
    const module = device.createShaderModule({ code });
    const info = await module.getCompilationInfo();
    await device.popErrorScope();

    const errors = info.messages.filter(message => message.type === 'error');
    if (errors.length === 0) {
        console.log(`OK ${file}`);
        continue;
    }

    ++failed;
    console.log(`FAIL ${file}`);
    const lines = code.split('\n');
    for (const error of errors) {
        console.log(`  ${error.lineNum}:${error.linePos} ${error.message.split('\n')[0]}`);
        console.log(`    | ${(lines[error.lineNum - 1] ?? '').trim()}`);
    }
}

process.exit(failed ? 1 : 0);
