//! Stock handler calls
//! ===================
//!
//! Defines the stock-script facet and interprets the two payload verdict
//! encodings used by supported shipped handlers. String-status handlers use
//! `OK`/`ERROR`; resource and export handlers use numeric `0`/`1`. Handlers
//! without a `status` field are deserialized unchanged.

use serde::{Serialize, de::DeserializeOwned};
use serde_json::Value;

use crate::{CallErr, WbClient};

/// Stock script handlers shipped with Workbench game scripts.
#[derive(Debug, Clone, Copy)]
pub struct Stock<'client> {
    pub(crate) client: &'client WbClient,
}

impl Stock<'_> {
    pub(super) async fn call<P: Serialize, R: DeserializeOwned>(
        &self,
        api_func: &str,
        params: P,
    ) -> Result<R, CallErr> {
        let response = self.client.call_raw(api_func, params, None).await?;
        self.validate_response(api_func, &response)?;
        serde_json::from_value(response).map_err(|source| CallErr::Deserialize {
            api_func: api_func.to_string(),
            source,
        })
    }

    fn validate_response(&self, api_func: &str, response: &Value) -> Result<(), CallErr> {
        let Some(status) = response.get("status") else {
            return Ok(());
        };

        let rejected = match status {
            Value::String(status) if status == "OK" => false,
            Value::String(status) if status == "ERROR" => true,
            Value::Number(status) if status.as_i64() == Some(0) => false,
            Value::Number(status) if status.as_i64() == Some(1) => true,
            status => {
                return Err(CallErr::InvalidHandlerResponse {
                    api_func: api_func.to_string(),
                    reason: format!("unknown stock handler status {status}"),
                });
            }
        };

        if rejected {
            let message = response
                .get("message")
                .and_then(Value::as_str)
                .unwrap_or("<no message>")
                .to_string();
            let code = response
                .get("code")
                .and_then(Value::as_str)
                .filter(|code| !code.is_empty())
                .map(str::to_string);
            return Err(CallErr::Rejected {
                api_func: api_func.to_string(),
                message,
                code,
            });
        }

        Ok(())
    }
}
