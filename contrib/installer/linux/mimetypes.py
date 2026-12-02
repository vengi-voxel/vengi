#!/usr/bin/env python3

import os
import re
import xml.etree.ElementTree as ET

def get_script_dir():
    return os.path.dirname(os.path.realpath(__file__))

def comment_excludes(xml_file, comment_key):
    with open(xml_file, encoding="utf-8") as infile:
        text = infile.read()
    match = re.search(rf"{re.escape(comment_key)}:\s*(.*?)\s*-->", text)
    if not match:
        return set()
    return {item.strip() for item in match.group(1).split(";") if item.strip()}

def extract_mimetype_list(xml_file, exclude=None):
    ns = {'x': 'http://www.freedesktop.org/standards/shared-mime-info'}
    tree = ET.parse(xml_file)
    root = tree.getroot()
    mimetypes = sorted(set(elem.attrib['type'] for elem in root.findall(".//x:mime-type", ns)))
    if exclude:
        mimetypes = [mime for mime in mimetypes if mime not in exclude]
    return mimetypes

def extract_mimetypes(xml_file, exclude=None):
    return ';'.join(extract_mimetype_list(xml_file, exclude))

def replace_prefixed_line(file_path, prefix, value):
    tmp_file = file_path + ".tmp"
    with open(file_path, "r", encoding="utf-8") as infile, open(tmp_file, "w", encoding="utf-8") as outfile:
        for line in infile:
            if line.startswith(prefix):
                outfile.write(f"{prefix}{value}\n")
            else:
                outfile.write(line)
    os.replace(tmp_file, file_path)

def replace_python_mimetypes(file_path, all_mimes, to_vengi_mimes):
    with open(file_path, "r", encoding="utf-8") as infile:
        content = infile.read()
    all_entries = "\n".join(f'    "{mime}",' for mime in all_mimes)
    to_vengi_entries = "\n".join(f'    "{mime}",' for mime in to_vengi_mimes)
    replacement = (
        f"# BEGIN MIMETYPES\n"
        f"VOXEL_MIMETYPES = frozenset({{\n{all_entries}\n}})\n"
        f"VOXEL_TO_VENGI_MIMETYPES = frozenset({{\n{to_vengi_entries}\n}})\n"
        f"# END MIMETYPES"
    )
    updated, count = re.subn(r"# BEGIN MIMETYPES.*?# END MIMETYPES", replacement, content, flags=re.S)
    if count != 1:
        raise RuntimeError(f"Expected single # BEGIN MIMETYPES block in {file_path}")
    tmp_file = file_path + ".tmp"
    with open(tmp_file, "w", encoding="utf-8") as outfile:
        outfile.write(updated)
    os.replace(tmp_file, file_path)

def main():
    base_dir = get_script_dir()
    os.chdir(base_dir)

    mime_xml = "x-voxel.xml"
    desktop_file = "voxedit.desktop.in"
    thumbnailer_file = "thumbnailer.thumbnailer.in"
    nemo_convert_file = "voxconvert.nemo_action.in"
    nemo_ui_file = "voxconvertui.nemo_action.in"
    dolphin_file = "voxconvert.servicemenu.desktop.in"
    nautilus_file = "voxconvert.nautilus.py.in"

    mimetypes = extract_mimetypes(mime_xml)
    thumbnailer_mimetypes = extract_mimetypes(mime_xml, comment_excludes(mime_xml, "thumbnailer-exclude"))
    context_mimetypes_all = extract_mimetype_list(mime_xml, comment_excludes(mime_xml, "contextmenu-exclude"))
    context_mimetypes_to_vengi = extract_mimetype_list(mime_xml, comment_excludes(mime_xml, "contextmenu-to-vengi-exclude"))

    replace_prefixed_line(desktop_file, "MimeType=", mimetypes)
    replace_prefixed_line(thumbnailer_file, "MimeType=", thumbnailer_mimetypes)
    replace_prefixed_line(nemo_convert_file, "Mimetypes=", ';'.join(context_mimetypes_to_vengi) + ';')
    replace_prefixed_line(nemo_ui_file, "Mimetypes=", ';'.join(context_mimetypes_all) + ';')
    replace_prefixed_line(dolphin_file, "MimeType=", ';'.join(context_mimetypes_all) + ';')
    replace_python_mimetypes(nautilus_file, context_mimetypes_all, context_mimetypes_to_vengi)

    print(
        f"Updated MimeType lines in {desktop_file}, {thumbnailer_file}, "
        f"{nemo_convert_file}, {nemo_ui_file}, {dolphin_file}, and {nautilus_file}"
    )

if __name__ == "__main__":
    main()
