import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

export class CompilerError extends Error {
  constructor(message: string) {
    super(message);
    this.name = "CompilerError";
  }
}

export interface Compiler {
  compile(descsetBytes: Uint8Array, yamlText: string): Uint8Array;
  decompile(descsetBytes: Uint8Array, specBytes: Uint8Array): string;
}

interface PaCompilerModule {
  _malloc(size: number): number;
  _free(ptr: number): void;
  _pa_compile(
    descset: number,
    descsetLen: number,
    yaml: number,
    yamlLen: number,
    outPtr: number,
    outLenPtr: number,
  ): number;
  _pa_decompile(
    descset: number,
    descsetLen: number,
    spec: number,
    specLen: number,
    outPtr: number,
    outLenPtr: number,
  ): number;
  _pa_free_output(ptr: number): void;
  HEAPU8: Uint8Array;
  UTF8ToString(ptr: number): string;
  lengthBytesUTF8(str: string): number;
  stringToUTF8(str: string, ptr: number, maxLen: number): void;
}

type PaCompilerFactory = (
  config?: Record<string, unknown>,
) => Promise<PaCompilerModule>;

const packageRoot = join(dirname(fileURLToPath(import.meta.url)), "..");
const distDir = join(packageRoot, "dist");

async function loadWasmModule(): Promise<PaCompilerModule> {
  const wasmUrl = pathToFileURL(join(distDir, "pa_compiler.js")).href;
  const imported = await import(wasmUrl);
  const createPaCompilerModule = (imported.default ?? imported) as PaCompilerFactory;
  return createPaCompilerModule({
    wasmBinary: readFileSync(join(distDir, "pa_compiler.wasm")),
    locateFile: (path: string) => join(distDir, path),
  });
}

function readSize(module: PaCompilerModule, ptr: number): number {
  const view = new DataView(module.HEAPU8.buffer);
  return view.getUint32(ptr, true);
}

function readPtr(module: PaCompilerModule, ptr: number): number {
  const view = new DataView(module.HEAPU8.buffer);
  return view.getUint32(ptr, true);
}

function compileWithModule(
  module: PaCompilerModule,
  descsetBytes: Uint8Array,
  yamlText: string,
): Uint8Array {
  const descPtr = module._malloc(descsetBytes.length);
  module.HEAPU8.set(descsetBytes, descPtr);

  const yamlLen = module.lengthBytesUTF8(yamlText);
  const yamlPtr = module._malloc(yamlLen + 1);
  module.stringToUTF8(yamlText, yamlPtr, yamlLen + 1);

  const outBufPtrSlot = module._malloc(4);
  const outLenSlot = module._malloc(4);

  const errPtr = module._pa_compile(
    descPtr,
    descsetBytes.length,
    yamlPtr,
    yamlLen,
    outBufPtrSlot,
    outLenSlot,
  );

  module._free(descPtr);
  module._free(yamlPtr);

  if (errPtr !== 0) {
    const msg = module.UTF8ToString(errPtr);
    module._pa_free_output(errPtr);
    module._free(outBufPtrSlot);
    module._free(outLenSlot);
    throw new CompilerError(msg);
  }

  const outPtr = readPtr(module, outBufPtrSlot);
  const outLen = readSize(module, outLenSlot);
  const bytes = module.HEAPU8.slice(outPtr, outPtr + outLen);
  module._pa_free_output(outPtr);
  module._free(outBufPtrSlot);
  module._free(outLenSlot);
  return bytes;
}

function decompileWithModule(
  module: PaCompilerModule,
  descsetBytes: Uint8Array,
  specBytes: Uint8Array,
): string {
  const descPtr = module._malloc(descsetBytes.length);
  module.HEAPU8.set(descsetBytes, descPtr);

  const specPtr = module._malloc(specBytes.length);
  module.HEAPU8.set(specBytes, specPtr);

  const outTextPtrSlot = module._malloc(4);
  const outLenSlot = module._malloc(4);

  const errPtr = module._pa_decompile(
    descPtr,
    descsetBytes.length,
    specPtr,
    specBytes.length,
    outTextPtrSlot,
    outLenSlot,
  );

  module._free(descPtr);
  module._free(specPtr);

  if (errPtr !== 0) {
    const msg = module.UTF8ToString(errPtr);
    module._pa_free_output(errPtr);
    module._free(outTextPtrSlot);
    module._free(outLenSlot);
    throw new CompilerError(msg);
  }

  const textPtr = readPtr(module, outTextPtrSlot);
  const textLen = readSize(module, outLenSlot);
  const yaml = module.UTF8ToString(textPtr).slice(0, textLen);
  module._pa_free_output(textPtr);
  module._free(outTextPtrSlot);
  module._free(outLenSlot);
  return yaml;
}

export async function createCompiler(): Promise<Compiler> {
  const module = await loadWasmModule();
  return {
    compile(descsetBytes, yamlText) {
      return compileWithModule(module, descsetBytes, yamlText);
    },
    decompile(descsetBytes, specBytes) {
      return decompileWithModule(module, descsetBytes, specBytes);
    },
  };
}
