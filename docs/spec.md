# MIST language spec (v0.1)

## Lexical
- Identifiers: `[A-Za-z_][A-Za-z0-9_]*`
- Numbers: integer sequences (no floats in v0.1)
- Strings: double-quoted with backslash escapes, e.g. "hello\n"
- Comments: `//` to end-of-line

## Syntax (informal)
- Statements end with `;`
- Blocks: `{ ... }`
- Keywords: `print`, `if`, `else`, `while`, `fn`, `return`, `import`

## Grammar (short)
