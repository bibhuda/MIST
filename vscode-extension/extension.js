const vscode = require('vscode');
const path = require('path');

function activate(context) {
    let extPath = vscode.workspace.rootPath || '';
    const mistBin = path.join(extPath, 'mist'); // assumes built binary in workspace root

    context.subscriptions.push(vscode.commands.registerCommand('mist.openTerminal', () => {
        const term = vscode.window.createTerminal({ name: 'MIST REPL' });
        term.show();
        term.sendText(mistBin);
    }));

    context.subscriptions.push(vscode.commands.registerCommand('mist.runFile', () => {
        const editor = vscode.window.activeTextEditor;
        if (!editor) { vscode.window.showInformationMessage('Open a .mist file first'); return; }
        const file = editor.document.fileName;
        const term = vscode.window.createTerminal({ name: 'MIST Run' });
        term.show();
        term.sendText(`${mistBin} run "${file}"`);
    }));

    context.subscriptions.push(vscode.commands.registerCommand('mist.pkgCreate', async () => {
        const pkg = await vscode.window.showInputBox({ prompt: 'Package name' });
        if (!pkg) return;
        const term = vscode.window.createTerminal({ name: 'MIST pkg create' });
        term.show();
        term.sendText(`${mistBin} pkg create ${pkg}`);
    }));
}
exports.activate = activate;

function deactivate() {}
exports.deactivate = deactivate;
