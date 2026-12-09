"""The effect op registry (Source/Lockdown/Private/Combat/LDEffectOps.cpp) is the one list of effect operations: DemoContent
reads its op sets from it, so it must hold every ELDDemoEffectOp once, under the name the data uses."""
import json
from pathlib import Path
import re
import unittest

from CatalogTools import native_ids
import DemoContent as content

FLAGS_HEADER = Path("Source", "Lockdown", "Public", "Combat", "LDEffectOps.h")


class EffectOpRegistryTests(unittest.TestCase):
    def test_one_row_per_enum_op_under_its_data_name(self):
        enum = native_ids(content.ROOT, content.NATIVE_IDS, "ELDDemoEffectOp")
        text = (content.ROOT / content.EFFECT_OP_REGISTRY).read_text(encoding="utf-8")
        rows = re.findall(r'\{\.Op=Op::(\w+), \.Name=TEXT\("([a-z0-9_]+)"\)', text)
        self.assertEqual([op for op, _ in rows], sorted(enum, key=enum.get), "every enum op once, in native id order")
        for op, name in rows:
            self.assertEqual(name, re.sub(r"(?<!^)(?=[A-Z])", "_", op).lower(), op)
        ids = json.loads((content.ROOT / content.IDS_SOURCE).read_text(encoding="utf-8"))["effect_ops"]
        self.assertEqual(set(ids), content.EFFECT_OPS)
        self.assertEqual(len(content.EFFECT_OP_FLAGS), len(rows), "DemoContent read every row")

    def test_flags_are_registry_flags(self):
        header = (content.ROOT / FLAGS_HEADER).read_text(encoding="utf-8")
        known = set(re.findall(r"^\s*(\w+) = 1 << \d+,", header, re.MULTILINE))
        self.assertIn("CardOnly", known)
        for name, flags in content.EFFECT_OP_FLAGS.items():
            self.assertLessEqual(flags, known, name)

    def test_card_forms_read_from_the_registry(self):
        self.assertFalse(content.BUILD_PAYLOAD_OPS & content.BUILD_MODIFIER_OPS)
        self.assertFalse(content.BUILD_PAYLOAD_OPS & content.CARD_ONLY_OPS, "a build payload is authored in its active form")
        self.assertLessEqual(content.BUILD_MODIFIER_OPS, content.CARD_ONLY_OPS)
        self.assertLessEqual(content.CAMP_CARD_OPS, content.FORM_OPS["body"])
        self.assertIn("dash_contact_reset", content.FORM_OPS["body"])
        self.assertIn("damage", content.FORM_OPS["build"])


if __name__ == "__main__":
    unittest.main()
