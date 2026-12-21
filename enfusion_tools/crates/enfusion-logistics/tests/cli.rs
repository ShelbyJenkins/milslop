#![cfg(feature = "cli")]
#![expect(
    clippy::expect_used,
    reason = "process-boundary fixtures fail immediately with captured stdout and stderr context"
)]

use std::{fs, process::Command};

const ADDON: &str = "1111111111111111";

const fn quartermaster() -> &'static str {
    env!("CARGO_BIN_EXE_reforger-quartermaster")
}

#[test]
fn removal_refuses_an_incomplete_inventory_with_a_failure_exit() {
    let temp = tempfile::tempdir().expect("create CLI fixture root");
    let root_file = temp.path().join("not-a-root");
    fs::write(&root_file, b"must remain unchanged").expect("write non-directory root");

    let output = Command::new(quartermaster())
        .arg("remove")
        .arg(ADDON)
        .arg(&root_file)
        .output()
        .expect("run quartermaster remove");

    assert_eq!(output.status.code(), Some(1));
    assert!(
        output.stdout.is_empty(),
        "a refused command has no success report"
    );
    let stderr = String::from_utf8(output.stderr).expect("CLI stderr is UTF-8");
    assert!(
        stderr.contains("refusing removal because the inventory scan was incomplete"),
        "{stderr}"
    );
    assert!(stderr.contains("UnsafePath"), "{stderr}");
    assert_eq!(
        fs::read(&root_file).expect("read retained root file"),
        b"must remain unchanged"
    );
}

#[test]
fn incomplete_acquisition_writes_its_report_and_returns_failure() {
    let temp = tempfile::tempdir().expect("create CLI fixture root");
    let scratch = temp.path().join("scratch");
    let target = temp.path().join("target");

    // A pinned request avoids Workshop I/O. The quartermaster executable is
    // a valid direct file but not a dedicated server: the child rejects the
    // server-only flags immediately, deterministically driving ServerExited.
    let output = Command::new(quartermaster())
        .arg("acquire")
        .arg(ADDON)
        .arg("--version")
        .arg("1.0.0")
        .arg("--server")
        .arg(quartermaster())
        .arg("--scratch")
        .arg(&scratch)
        .arg("--target")
        .arg(&target)
        .output()
        .expect("run quartermaster acquisition");

    assert_eq!(output.status.code(), Some(1));
    assert!(
        output.stderr.is_empty(),
        "the report is a typed outcome, not a CLI error"
    );
    let report = String::from_utf8(output.stdout).expect("CLI report is UTF-8");
    assert!(report.contains("state: ServerExited"), "{report}");
    assert!(report.contains("process_started: true"), "{report}");
    assert!(report.contains("pending: ["), "{report}");
    assert!(report.contains("artifacts: Some("), "{report}");
}
