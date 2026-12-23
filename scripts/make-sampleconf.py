#!/usr/bin/env python3
"""Generates sample.conf from config-schema.json
"""
import os
import sys
import json
import textwrap

schema_file = os.path.join(os.path.dirname(__file__), "..", "resources", "config-schema.json")
section_order = [
    "logging",
    "generic",
    "sip",
    "ua",
    "media",
    "account0",
    "auth0",
    "audio",
    "preferred_identity_0",
    "dialtones",
    "emergency_0",
    "ldap0",
    "carddav0",
    "jitsi",
    "chat0",
    "eds-contacts",
    "akonadi-contacts",
    "caldav0",
    "eds-calendar",
    "akonadi-calendar",
    "toggler_0",
    "windows_shortcuts",
    "template",
]


def to_string(value,  type : str) -> str:
    if type == "boolean":
        return str(value).lower()
    elif type in ("integer", "number"):
        return str(value)
    elif type == "string":
        if value == "":
            return f"\"\""
        return value
    elif type == "array":
        return "[" + ", ".join(map(str, value)) + "]"

    return value

# Formats a value the way QSettings expects it in an INI file
def to_ini_value(value, type : str) -> str:
    if type == "array":
        return ",".join(to_ini_value(item, "string") for item in value)
    elif type == "string":
        if value == "":
            return f"\"\""
        value = value.replace("\\", "\\\\")
        if value.startswith("@"):
            value = "@" + value
        if "," in value or ";" in value:
            return f"\"{value}\""
        return value

    return to_string(value, type)

def generate_entry(name : str, config : dict, is_section = False, has_pattern = False) -> str:
    entry = ""
    if "description" in config:
        dsc = config["description"].replace("\u001F", "\n    ")
        for line in dsc.splitlines():
            indent = line[:len(line) - len(line.lstrip(" "))]
            for subline in textwrap.wrap(line, width=80, subsequent_indent=indent):
                entry += f"## {subline}\n"
    if config.get("type", None) == "enum":
        if "enum" in config and len(config["enum"]) > 0:
            entry += f"## Possible values: {', '.join(map(str, config['enum']))}\n"
    elif config.get("type", None) == "array":
        if "items" in config and "enum" in config["items"] and len(config["items"]["enum"]) > 0:
            entry += f"## Possible values: {', '.join(map(str, config['items']['enum']))}\n"

    if is_section is True:
        entry += f"#[{name}]" if not config.get("x-uncommented", False) else f"[{name}]"
    else:
        if "default" in config:
            entry += f"## default: {to_string(config["default"], config["type"])}\n"
        if config.get("x-uncommented", False):
            entry += f"{config.get("x-uncommented-name", None) or name}="
        else:
            entry += f"#{name}="

        if config.get("x-uncommented", False) and "x-uncommented-example" in config:
            entry += to_ini_value(config["x-uncommented-example"], config["type"])
        elif "examples" in config and len(config["examples"]) > 0:
            entry += to_ini_value(config["examples"][0], config["type"])
        elif "default" in config:
            entry += to_ini_value(config["default"], config["type"])
    return entry.rstrip() + "\n"

def main():
    if os.path.exists(schema_file):
        config = ""
        with open(schema_file, "r") as f:
            data = json.load(f)
            sections = []
            for name, entry_config in data["properties"].items():
                sections.append((name, entry_config, False))

            for name, entry_config in data["patternProperties"].items():
                section = name.replace("^", "")
                section = section.replace("\\d+$", "0")
                sections.append((section, entry_config, True))

            sections.sort(key=lambda e: section_order.index(e[0]) if e[0] in section_order else len(section_order))

            for (section, section_config, has_pattern) in sections:
                config += generate_entry(section, section_config, True)

                if "properties" in section_config:
                    for prop, prop_config in section_config["properties"].items():
                        config += generate_entry(prop, prop_config, False) + "\n"

                if "patternProperties" in section_config:
                    for prop, prop_config in section_config["patternProperties"].items():
                        config += generate_entry(prop, prop_config, False) + "\n"

        print(config)
    else:
        print(f"{schema_file} not found")
        sys.exit(1)

if __name__ == "__main__":
    main()
