"""The effect op registry's field rows (LDEffectOps.cpp FieldTable) are the one source of each op's data fields: the importer
reads them, content.schema.json must say the same (its per-op shapes are checked here, not hand-kept), DemoContent.py checks
their bounds and the native fixture export lands each field in the member its row names."""
import json
import unittest

import DemoContent as content
import ExportDemoNativeFixtures as export

# The content.schema.json definition each field kind takes (Count and Flag are inline).
SCHEMA_REFS = {"Points": "points", "Hp": "hp", "Momentum": "momentum", "Probability": "probability",
               "Multiplier": "multiplier", "Sec": "sec", "PositiveSec": "positive_sec", "Cm": "cm", "Speed": "speed",
               "Angle": "angle", "AttackRate": "attack_rate"}


def schema_shape(op, fields):
    """The schema's oneOf entry for an op read from its field rows."""
    properties = {"op": {"const": op}}
    for field in fields:
        properties[field.key] = ({"type": "integer", "minimum": field.min, "maximum": field.max} if field.unit == "Count"
                                 else {"type": "boolean"} if field.unit == "Flag"
                                 else {"$ref": "#/$defs/" + SCHEMA_REFS[field.unit]})
    return {"type": "object", "additionalProperties": False,
            "required": ["op", *(field.key for field in fields if not field.optional)], "properties": properties}


def sample(field, index):
    """A wire value inside the row's bounds, distinct per row so a swapped member shows."""
    if field.unit in content.FIXED_FIELD_UNITS:
        unit, storage = content.FIXED_FIELD_UNITS[field.unit]
        return {"unit": unit, storage: min(max(field.min + 1 + index, field.min), field.max)}
    if field.unit in content.RATIONAL_FIELD_UNITS:
        return {"unit": content.RATIONAL_FIELD_UNITS[field.unit], "numerator": index + 1, "denominator": 1}
    return min(max(field.min + 1 + index, field.min), field.max) if field.unit == "Count" else True


class EffectFieldSpecTests(unittest.TestCase):
    def test_every_op_is_row_read_or_custom(self):
        custom = content.ops_with("CustomFields")
        self.assertEqual(set(content.EFFECT_FIELDS) | custom, set(content.EFFECT_OPS))
        self.assertFalse(set(content.EFFECT_FIELDS) & custom, "a CustomFields op has no field rows")
        self.assertGreater(len(content.EFFECT_FIELDS), 100)

    def test_schema_shapes_are_the_field_rows(self):
        schema = json.loads((content.ROOT / content.SCHEMA_SOURCE).read_text(encoding="utf-8"))
        entries = {entry["properties"]["op"]["const"]: entry for entry in schema["$defs"]["effect"]["oneOf"]}
        self.assertEqual(set(entries), set(content.EFFECT_OPS), "one schema shape per registry op")
        for op, fields in content.EFFECT_FIELDS.items():
            expected = schema_shape(op, fields)
            actual = dict(entries[op])
            # Required keys are a set; the schema keeps them in authored order.
            self.assertEqual(sorted(actual.pop("required")), sorted(expected.pop("required")), op)
            self.assertEqual(actual, expected,
                             f"{op}: content.schema.json must read {json.dumps(schema_shape(op, fields), ensure_ascii=False)}")

    def test_export_lands_each_field_in_its_member(self):
        for op, fields in content.EFFECT_FIELDS.items():
            value = {"op": op, "opcode": 1, **{field.key: sample(field, index) for index, field in enumerate(fields)}}
            result = export.effect(value)
            for index, field in enumerate(fields):
                with self.subTest(op=op, key=field.key):
                    wire = sample(field, index)
                    expected = (export.rational(wire) if field.unit in content.RATIONAL_FIELD_UNITS
                                else wire if field.unit in ("Count", "Flag") else export.scalar(wire))
                    self.assertEqual(result[field.member], expected)

    def test_validator_reads_the_row_bounds(self):
        for op, fields in content.EFFECT_FIELDS.items():
            value = {"op": op, **{field.key: sample(field, index) for index, field in enumerate(fields)}}
            content._validate_effect_fields(value, op)
            for index, field in enumerate(fields):
                if field.unit == "Flag" or (field.min == 0 and field.max == content.INT64_MAX and field.unit != "Count"
                                            and field.unit not in content.RATIONAL_FIELD_UNITS):
                    continue
                with self.subTest(op=op, key=field.key):
                    bad = json.loads(json.dumps(value))
                    if field.unit in content.RATIONAL_FIELD_UNITS:
                        bad[field.key]["numerator"] = 0
                    elif field.unit == "Count":
                        bad[field.key] = field.max + 1
                    else:
                        storage = content.FIXED_FIELD_UNITS[field.unit][1]
                        bad[field.key][storage] = field.min - 1 if field.min > 0 else field.max + 1
                    with self.assertRaisesRegex(content.ContentError, "NumericDomain"):
                        content._validate_effect_fields(bad, op)


if __name__ == "__main__":
    unittest.main()
