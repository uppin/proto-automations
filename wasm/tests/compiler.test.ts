import { readFileSync } from "node:fs";
import { join } from "node:path";
import { fileURLToPath } from "node:url";
import { describe, expect, it } from "vitest";
import { CompilerError, createCompiler } from "@proto-automations/compiler";

const wasmDir = fileURLToPath(new URL("..", import.meta.url));
const fixturesDir = join(wasmDir, "..", "test_host", "fixtures");

const kDemoSpecReferenceBytes = new Uint8Array([
  0x0a, 0x1b, 0x08, 0x01, 0x12, 0x0a, 0x62, 0x75, 0x74, 0x74, 0x6f, 0x6e, 0x5f, 0x6d, 0x73, 0x67,
  0x1a, 0x0b, 0x08, 0x01, 0x12, 0x07, 0x70, 0x72, 0x65, 0x73, 0x73, 0x65, 0x64,
  0x10, 0x01,
  0x1a, 0x03, 0x12, 0x01, 0x01,
  0x1a, 0x05, 0x08, 0x05, 0x52, 0x01, 0x00,
  0x2a, 0x17, 0x08, 0x01, 0x12, 0x13, 0x0a, 0x11, 0x0a, 0x0f, 0x6f, 0x6e, 0x5f, 0x62, 0x75,
  0x74, 0x74, 0x6f, 0x6e, 0x5f, 0x70, 0x72, 0x65, 0x73, 0x73,
]);

function loadFixture(name: string): Uint8Array {
  return new Uint8Array(readFileSync(join(fixturesDir, name)));
}

function loadFixtureText(name: string): string {
  return readFileSync(join(fixturesDir, name), "utf8");
}

describe("createCompiler", () => {
  it("resolves", async () => {
    const compiler = await createCompiler();
    expect(compiler).toBeDefined();
    expect(typeof compiler.compile).toBe("function");
    expect(typeof compiler.decompile).toBe("function");
  });
});

describe("compile", () => {
  it("button yaml matches reference bytes", async () => {
    const compiler = await createCompiler();
    const descset = loadFixture("button.descset");
    const yaml = loadFixtureText("button.yaml");
    const bytes = compiler.compile(descset, yaml);
    expect(bytes).toEqual(kDemoSpecReferenceBytes);
  });

  it("throws CompilerError on invalid yaml", async () => {
    const compiler = await createCompiler();
    const descset = loadFixture("button.descset");
    expect(() => compiler.compile(descset, "not: [valid")).toThrow(CompilerError);
  });

  it("throws CompilerError on unknown root message", async () => {
    const compiler = await createCompiler();
    const descset = loadFixture("button.descset");
    const yaml = `messages:
  - id: ButtonMsg
    fields:
      - { tag: pressed }
root: NoSuchMessage
triggers:
  - when: { rising: pressed }
    do: [{ call: noop }]
`;
    expect(() => compiler.compile(descset, yaml)).toThrow(CompilerError);
  });
});

describe("decompile", () => {
  it("roundtrip recompiles to same bytes", async () => {
    const compiler = await createCompiler();
    const descset = loadFixture("button.descset");
    const yaml = loadFixtureText("button.yaml");
    const first = compiler.compile(descset, yaml);
    const yaml2 = compiler.decompile(descset, first);
    const second = compiler.compile(descset, yaml2);
    expect(second).toEqual(first);
  });

  it("throws CompilerError on invalid spec bytes", async () => {
    const compiler = await createCompiler();
    const descset = loadFixture("button.descset");
    const garbage = new Uint8Array([0xde, 0xad, 0xbe, 0xef]);
    expect(() => compiler.decompile(descset, garbage)).toThrow(CompilerError);
  });
});
