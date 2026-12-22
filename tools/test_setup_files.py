"""tools/setup_files.txt is what every package (Windows, Linux, macOS, Android) ships for setup: it must hold each script and data file that setup can reach, and nothing that is missing."""
import ast, re, unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent


def reachable():
    seen, todo = {'prepare.py'}, ['prepare.py']
    while todo:
        found = set()
        for node in ast.walk(ast.parse((TOOLS / todo.pop()).read_text(encoding='utf-8'))):
            if isinstance(node, ast.Import): found |= {a.name.split('.')[0] + '.py' for a in node.names}
            elif isinstance(node, ast.ImportFrom) and node.module: found.add(node.module.split('.')[0] + '.py')
            elif isinstance(node, ast.Constant) and isinstance(node.value, str) and re.fullmatch(r'[\w-]+(\.[\w-]+)+', node.value):   # run_tool('x.py') and data files opened by name
                found |= {folder + node.value for folder in ('', 'data/', 'fonts/')}
        for name in found:
            if name not in seen and (TOOLS / name).is_file():
                seen.add(name)
                if name.endswith('.py'): todo.append(name)
    return seen


class SetupFiles(unittest.TestCase):
    def test_everything_setup_uses_is_packaged(self):
        listed = set((TOOLS / 'setup_files.txt').read_text().split())
        self.assertGreater(len(reachable()), 40)
        self.assertEqual(sorted(reachable() - listed), [])
        self.assertEqual([f for f in sorted(listed) if not (TOOLS / f).is_file()], [])


if __name__ == '__main__':
    unittest.main()
