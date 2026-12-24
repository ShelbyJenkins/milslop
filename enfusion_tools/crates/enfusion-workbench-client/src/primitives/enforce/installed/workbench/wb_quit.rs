use serde::{Deserialize, Serialize};

use crate::{CallErr, WbClient};

/// An acknowledgement returned before Workbench completes a requested exit.
#[derive(Debug, Clone, PartialEq, Eq)]
#[must_use]
pub struct WbQuit {
    confirm_token: String,
}

impl WbQuit {
    const HANDLER: &str = "EWC_Quit";

    /// Requests `Workbench.Exit(0)` after proving the managed helper is
    /// current. The caller owns document, save, and process-exit
    /// verification; an acknowledgement does not prove that Workbench exited.
    pub(crate) async fn try_quit(client: &WbClient, confirm_token: &str) -> Result<Self, CallErr> {
        Self::require_token(confirm_token)?;

        let response: Response = client
            .helper()
            .call_current(Self::HANDLER, Request { confirm_token })
            .await?;

        Ok(Self {
            confirm_token: response.confirm_token,
        })
    }

    fn require_token(confirm_token: &str) -> Result<(), CallErr> {
        if confirm_token.is_empty() || confirm_token.chars().any(char::is_control) {
            return Err(CallErr::Rejected {
                api_func: Self::HANDLER.to_string(),
                message: "quit confirmation token is empty or contains control characters"
                    .to_string(),
                code: Some("invalid-confirm-token".to_string()),
            });
        }
        Ok(())
    }

    /// Returns the token echoed by the handler.
    #[must_use]
    pub fn confirm_token(&self) -> &str {
        &self.confirm_token
    }

    /// Builds an acknowledgement without a wire round trip, for quit
    /// classification fixtures.
    #[cfg(test)]
    pub(crate) fn acknowledged(confirm_token: &str) -> Self {
        Self {
            confirm_token: confirm_token.to_string(),
        }
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct Request<'request> {
    confirm_token: &'request str,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct Response {
    confirm_token: String,
}
