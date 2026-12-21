//! Workbench NET API wire conventions.

/// Serde policy for an Enforce Script `bool`, represented on the JSON wire as
/// an integer. Deserialization also accepts a JSON boolean because some live
/// handlers disagree with the transcribed schemas.
#[derive(Debug, Clone, Copy)]
pub struct IntBool;

impl IntBool {
    #[expect(
        clippy::trivially_copy_pass_by_ref,
        reason = "Serde field adapters receive values by reference"
    )]
    pub fn serialize<S>(value: &bool, serializer: S) -> Result<S::Ok, S::Error>
    where
        S: serde::Serializer,
    {
        serializer.serialize_i64(i64::from(*value))
    }

    pub fn deserialize<'de, D>(deserializer: D) -> Result<bool, D::Error>
    where
        D: serde::Deserializer<'de>,
    {
        deserializer.deserialize_any(IntBoolVisitor)
    }
}

struct IntBoolVisitor;

impl serde::de::Visitor<'_> for IntBoolVisitor {
    type Value = bool;

    fn expecting(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        formatter.write_str("a script bool integer or JSON boolean")
    }

    fn visit_i64<E>(self, value: i64) -> Result<bool, E>
    where
        E: serde::de::Error,
    {
        Ok(value != 0)
    }

    fn visit_u64<E>(self, value: u64) -> Result<bool, E>
    where
        E: serde::de::Error,
    {
        Ok(value != 0)
    }

    fn visit_bool<E>(self, value: bool) -> Result<bool, E>
    where
        E: serde::de::Error,
    {
        Ok(value)
    }
}

/// Deserialization policy for `Option<Value>` when `None` means the key was
/// absent, while a present JSON `null` must remain `Some(Value::Null)`.
#[derive(Debug, Clone, Copy)]
pub struct PresentValue;

impl PresentValue {
    pub fn deserialize<'de, D>(deserializer: D) -> Result<Option<serde_json::Value>, D::Error>
    where
        D: serde::Deserializer<'de>,
    {
        <serde_json::Value as serde::Deserialize<'de>>::deserialize(deserializer).map(Some)
    }
}
