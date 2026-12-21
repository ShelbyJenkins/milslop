//! duct-ops-enfusion - Dedicated-server add-on downloads
//! ====================================================

use enfusion_logistics::{
    AcquisitionState, AddonRequest, Downloader, Installation, InventoryIssue,
};

use super::*;

#[derive(Debug, Serialize)]
pub struct Download {
    pub state: AcquisitionState,
    pub requested: Vec<AddonRequest>,
    pub resolved: Vec<AddonRequest>,
    pub download_directory: String,
    pub process_started: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub process_status: Option<i32>,
    pub installed: Vec<AddonCopy>,
    pub arrived: Vec<AddonCopy>,
    pub pending: Vec<AddonRequest>,
    pub issues: Vec<InventoryIssue>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub artifacts: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub message: Option<String>,
}

impl Download {
    pub fn acquire(
        request: AddonRequest,
        target_directory: Option<&AbsolutePath>,
    ) -> Result<Self, Refusal> {
        let server = Installation::resolve()?.server()?;
        let scratch = std::env::temp_dir().join("duct-ops-workshop-acquire");
        let downloader = Downloader::new(server.path(), scratch)?;
        let report = match target_directory {
            Some(target) => downloader.acquire(target, request, std::iter::empty())?,
            None => downloader.acquire_client(request, std::iter::empty())?,
        };
        Ok(Self {
            state: report.state,
            requested: report.requested,
            resolved: report.resolved,
            download_directory: EnginePath::plain(&report.download_directory),
            process_started: report.process_started,
            process_status: report.process_status,
            installed: report.installed.iter().map(AddonCopy::from).collect(),
            arrived: report.arrived.iter().map(AddonCopy::from).collect(),
            pending: report.pending,
            issues: report
                .inventory_issues
                .into_iter()
                .map(inventory::plain_issue)
                .collect(),
            artifacts: report.artifacts.as_deref().map(EnginePath::plain),
            message: report.message,
        })
    }
}
