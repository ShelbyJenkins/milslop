use std::path::Path;

use super::{
    manifest::ManifestWriter, output::ExtractionOutput, plan::ExtractionPlan, writer::EntryWriter,
    *,
};

pub struct Extractor;

impl Extractor {
    pub fn extract<F, O>(
        catalog: &PakFiles,
        destination: &Path,
        options: PakExtractOptions,
        mut include: F,
        mut observe: O,
    ) -> Result<PakExtraction, PakExtractErr>
    where
        F: FnMut(&PakEntry<'_>) -> bool,
        O: FnMut(PakExtractProgress<'_>),
    {
        catalog.verify().map_err(PakExtractErr::Pak)?;
        let plan = ExtractionPlan::create(catalog, options, &mut include)?;
        let output = ExtractionOutput::create(destination, options.publication)?;

        let result = (|| {
            let include_hash = options.manifest == PakExtractManifest::Sha256;
            let extracted = EntryWriter::write(
                output.working(),
                plan.entries,
                include_hash,
                plan.total_bytes,
                &mut observe,
            )?;

            catalog.verify().map_err(PakExtractErr::Pak)?;
            let manifest_path = if options.manifest == PakExtractManifest::None {
                None
            } else {
                ManifestWriter::write(output.working(), &extracted)?;
                Some(output.destination().join(PAK_EXTRACTION_MANIFEST))
            };
            output.publish()?;

            Ok(PakExtraction {
                root: output.destination().to_path_buf(),
                entries: extracted,
                total_bytes: ByteSize::b(plan.total_bytes),
                manifest_path,
            })
        })();

        match result {
            Ok(extraction) => Ok(extraction),
            Err(original) if options.publication == PakExtractPublication::Atomic => {
                if let Err(source) = output.cleanup() {
                    Err(PakExtractErr::Cleanup {
                        staging: output.working().to_path_buf(),
                        original: Box::new(original),
                        source,
                    })
                } else {
                    Err(original)
                }
            }
            Err(error) => Err(error),
        }
    }
}
