"""Check iOS resource coverage and optionally list the owning records of every byte range.

Run from the repository root. The optional TSV on stdout contains offsets and sizes only.
"""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / 'content'))
import ios_packs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tsv', action='store_true')
    args = parser.parse_args()
    if args.tsv:
        print('build\tpack\trecord\tstart\tend_exclusive\tdecoded_bytes\tflags\talias_of')
    for build, families in [('hd10', ('ccrpad', 'ccrphn')), ('102', ('ccrphn',)),
                            ('v11os30', ('ccrret', 'ccrphn')), ('v112', ('ccrret', 'ccrphn'))]:
        records = spans = size = files = 0

        def count(pack, first):
            nonlocal records, spans, size, files
            owners = {}
            for i, span in enumerate(pack.spans):
                if args.tsv:
                    flags, decoded, _, _ = pack.entries[i]
                    print(build, pack.path.name, i, *span, decoded, flags >> 27, owners.get(span, ''), sep='\t')
                owners.setdefault(span, i)
            files += 1
            records += len(pack.entries)
            spans += len(owners)
            size += len(pack.data)

        rows = ios_packs.items(f'analysis/thin/CCR_ios_{build}', f'analysis/extracted/ios_{build}/Payload',
                               families, report=count)
        texts = sum(row[1] == 'text' for row in rows)
        print(f'{build}: {files} packs, {size} bytes, {spans} distinct ranges, {records} records, '
              f'{texts} text keys', file=sys.stderr if args.tsv else sys.stdout)


if __name__ == '__main__':
    main()
