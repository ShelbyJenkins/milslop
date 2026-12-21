#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd, thiserror::Error)]
#[error("`{parameter}` cannot take '{value}': {message}")]
pub struct ParamErr<T> {
    pub parameter: &'static str,
    pub value: T,
    pub message: &'static str,
}

impl<T> ParamErr<T> {
    pub const fn new(parameter: &'static str, value: T, message: &'static str) -> Self {
        Self {
            parameter,
            value,
            message,
        }
    }
}
