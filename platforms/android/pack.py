# pack.py out.zip folder [name]: adds a folder to a zip, creating it if needed. name is the path inside of the zip.
import pathlib, sys, zipfile

out, folder, under = sys.argv[1], pathlib.Path(sys.argv[2]), (sys.argv[3] + '/' if len(sys.argv) > 3 else '')
with zipfile.ZipFile(out, 'a', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    for file in sorted(folder.rglob('*')):
        if file.is_file(): z.write(file, under + file.relative_to(folder).as_posix())
