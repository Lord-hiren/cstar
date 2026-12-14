#!/usr/bin/env node
'use strict';

// Prints the command the ▶ Run button types into a terminal running
// <shellPath>, for <cli> and <file> (src/shell.js). Used by
// tests/editor/test_run_command_windows.ps1, which runs the printed command
// in that real shell on Windows.
//
//   node editors/vscode/test/run_command.js <shellPath> <cli> <file>

const path = require('path');
const { shellKind, runCommand } = require(path.join(__dirname, '..', 'src', 'shell.js'));

if (process.argv.length !== 5) {
  process.stderr.write('usage: run_command.js <shellPath> <cli> <file>\n');
  process.exit(2);
}
const [shellPath, cli, file] = process.argv.slice(2);
process.stdout.write(runCommand(shellKind(shellPath, process.platform), cli, file));
