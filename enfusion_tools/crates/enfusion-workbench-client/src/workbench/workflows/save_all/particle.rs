use super::*;

use crate::{
    CallErr, EditorWatch, UiaEvent, workbench::workflows::particle_save::save_particle_effect,
};

const PARTICLE_SAVE_BUDGET: Duration = Duration::from_secs(20);

pub(super) fn bound_destination(
    inspection: &WorkbenchInspection<'_>,
    resource_path: &str,
    window: &WindowSnapshot,
) -> Result<Destination, String> {
    let relative = resource_path
        .split_once('/')
        .filter(|(project, _)| *project == inspection.project_id())
        .map(|(_, relative)| relative)
        .ok_or("the Particle effect is outside the inspected project")?;
    let destination = Destination::resolve(
        inspection.project_root(),
        inspection.project_id(),
        Path::new(relative),
    )
    .map_err(|err| err.to_string())?;
    let title = window.title();
    if title.strip_suffix('*').unwrap_or(title) != destination.expected_clean_title()
        || window.automation_id() != ParticleEditor::ROOT_AUTOMATION_ID
        || window.class_name() != "ParticleEditor"
        || window.framework_id() != "Qt"
        || window.owner().is_some()
    {
        return Err("the Particle window does not identify the registered project effect".into());
    }
    Ok(destination)
}

pub(super) async fn registered_effect(
    inspection: &WorkbenchInspection<'_>,
    destination: &Destination,
) -> Result<RegisteredEffect, String> {
    let absolute = EnginePath::plain(destination.path()).replace('\\', "/");
    let client = inspection.guarded_client();
    let stock = client.stock();
    let registered = stock
        .get_relative_path(&absolute)
        .await
        .map_err(|err| err.to_string())?;
    if !registered.error_string.is_empty() {
        return Err(format!(
            "could not resolve the Particle resource. {}",
            registered.error_string
        ));
    }
    let resource = registered.rel_path.replace('\\', "/");
    let fingerprints = destination
        .registered_fingerprint(&resource)
        .map_err(|err| err.to_string())?
        .ok_or("the Particle file and metadata do not match the registered effect")?;
    let resolved = stock
        .get_resource_info_reply(&resource)
        .await
        .map_err(|err| err.to_string())?;
    if resolved.is_ok().is_none()
        || !resolved
            .resource_name
            .replace('\\', "/")
            .eq_ignore_ascii_case(&resource)
    {
        return Err("Workbench did not resolve the exact Particle resource".into());
    }
    Ok(RegisteredEffect {
        resource,
        fingerprints,
    })
}

impl ParticlePlan {
    pub(super) async fn save_bound(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        surface: &SaveSurface,
        before: &RegisteredEffect,
    ) -> Result<ParticleSaveCompletion, ParticleStageErr> {
        let before_error = |reason| ParticleStageErr::new(reason, None);
        let verify_dirty = || self.verify_bound_window(uia, self.window.title(), surface);
        verify_dirty().await.map_err(before_error)?;
        self.destination
            .verify_no_layers()
            .map_err(|err| before_error(err.to_string()))?;
        if registered_effect(inspection, &self.destination)
            .await
            .map_err(before_error)?
            != *before
        {
            return Err(before_error(
                "the Particle files changed before save".into(),
            ));
        }
        verify_dirty().await.map_err(before_error)?;
        self.destination
            .verify_bound_save_access()
            .map_err(|err| before_error(err.to_string()))?;
        let watch = EditorWatch::new(uia, self.window.handle())
            .map_err(|err| before_error(err.to_string()))?;
        let mut events = uia
            .subscribe()
            .map_err(|err| before_error(err.to_string()))?;
        let (pid, created) = (inspection.process_id(), inspection.process_creation());
        let path =
            Attempt::available_record(pid, created).map_err(|err| before_error(err.to_string()))?;
        let attempt =
            Attempt::begin_bound(path, pid, created, self.destination.path(), before.clone())
                .map_err(|err| before_error(err.to_string()))?;

        let client = inspection.guarded_client();
        let save = timeout(PARTICLE_SAVE_BUDGET, async {
            let accepted = save_particle_effect(&client)
                .await
                .map_err(BoundSaveErr::Call)?;
            if !accepted {
                return Err(BoundSaveErr::Unverified(
                    "Workbench rejected the Particle save".into(),
                ));
            }
            self.verify_bound_window(uia, self.destination.expected_clean_title(), surface)
                .await
                .map_err(BoundSaveErr::Unverified)?;
            self.destination
                .verify_no_layers()
                .map_err(|err| BoundSaveErr::Unverified(err.to_string()))?;
            let after = registered_effect(inspection, &self.destination)
                .await
                .map_err(BoundSaveErr::Unverified)?;
            if !after.resource.eq_ignore_ascii_case(&before.resource)
                || after.fingerprints[0] == before.fingerprints[0]
                || after.fingerprints[1] != before.fingerprints[1]
            {
                return Err(BoundSaveErr::Unverified(
                    "the Particle save did not verify changed effect bytes and original metadata"
                        .into(),
                ));
            }
            while let Some(event) = events
                .try_next()
                .map_err(|err| BoundSaveErr::Unverified(err.to_string()))?
            {
                if matches!(event.event(), UiaEvent::ModalOpened(_)) {
                    return Err(BoundSaveErr::Unverified(
                        "Workbench opened a prompt during the Particle save".into(),
                    ));
                }
            }
            Ok(after.fingerprints)
        })
        .await;
        drop(watch);
        let reason = match save {
            Ok(Ok(fingerprint)) => {
                return Ok(ParticleSaveCompletion::Saved {
                    destination: EnginePath::plain(self.destination.path()),
                    settled_record: attempt.settle(),
                    fingerprint,
                });
            }
            Ok(Err(BoundSaveErr::Call(err))) if definitely_not_sent(&err) => {
                return Ok(ParticleSaveCompletion::Cancelled {
                    reason: err.to_string(),
                    settled_record: attempt.settle(),
                });
            }
            Ok(Err(BoundSaveErr::Call(err))) => err.to_string(),
            Ok(Err(BoundSaveErr::Unverified(reason))) => reason,
            Err(_) => "the Particle save could not be verified before the deadline".into(),
        };
        Ok(ParticleSaveCompletion::Pending {
            record: attempt.into_record(),
            reason,
        })
    }

    async fn verify_bound_window(
        &self,
        uia: &WorkbenchUia,
        title: &str,
        surface: &SaveSurface,
    ) -> Result<(), String> {
        let before = &surface.0.windows;
        timeout(OBSERVATION_BUDGET, async {
            loop {
                let current = observe_workbench_editors(uia)
                    .await
                    .map_err(|err| SaveAllErr::Observation(err).to_string())?;
                let windows = &current.windows;
                let particle = windows
                    .iter()
                    .find(|window| same_frame(&self.window, window));
                if !current.inventory.all_editors_observed()
                    || before.len() != windows.len()
                    || before
                        .iter()
                        .any(|window| window != &self.window && !windows.contains(window))
                    || windows
                        .iter()
                        .any(|window| !window.enabled() || is_workbench_prompt(window))
                {
                    return Err("the Workbench save surface changed".into());
                }
                match particle.map(WindowSnapshot::title) {
                    Some(current) if current == title => return Ok(()),
                    Some(current) if current == self.window.title() => {
                        sleep(SAVE_OBSERVATION_INTERVAL).await;
                    }
                    _ => return Err("the exact Particle editor changed".into()),
                }
            }
        })
        .await
        .map_err(|_| {
            "the Particle editor did not show the expected title before the deadline".to_owned()
        })?
    }
}

enum BoundSaveErr {
    Call(CallErr),
    Unverified(String),
}
