//! Bounded file and memory transfers from Enforce over the loopback sidecar.

use super::*;

pub const PATH: &str = "/v1/connectors/transfer";

/// A single-use destination for bytes uploaded by the selected engine.
/// Dropping it discards any partial upload.
pub struct IncomingTransfer<'a> {
    sidecar: &'a HttpSidecar,
    destination: TransferDestination,
}

/// Routing information for the Enforce producer of a reserved transfer.
#[derive(Serialize)]
pub struct TransferDestination {
    port: NonZeroU16,
    id: String,
    words_per_chunk: usize,
}

impl HttpSidecar {
    /// Reserves one in-memory upload on this sidecar. Send its ID only to
    /// the producer selected for this operation.
    pub fn begin_transfer(&self, maximum_bytes: NonZeroUsize) -> io::Result<IncomingTransfer<'_>> {
        let body_limit = self
            .shared
            .runtime()
            .map_err(io::Error::other)?
            .config
            .maximum_body_bytes();
        let mut slot = self.shared.transfer.lock().map_err(poisoned)?;
        if slot.is_some() {
            return Err(io::Error::new(
                io::ErrorKind::WouldBlock,
                "a transfer is already pending",
            ));
        }
        let id = generated_token("upload");
        *slot = Some(Upload {
            id: id.clone(),
            maximum: maximum_bytes,
            total: None,
            bytes: Vec::new(),
            failure: None,
        });
        drop(slot);
        // An i32 occupies at most 11 decimal characters and a comma. Reserve the JSON envelope.
        let destination = TransferDestination {
            port: self.endpoint.port(),
            id,
            words_per_chunk: body_limit.saturating_sub(256) / 12,
        };
        Ok(IncomingTransfer {
            sidecar: self,
            destination,
        })
    }
}

impl IncomingTransfer<'_> {
    /// Pass this descriptor to the selected producer.
    #[must_use]
    pub const fn destination(&self) -> &TransferDestination {
        &self.destination
    }

    /// Returns the exact payload only after every byte has arrived.
    pub fn finish(self, timeout: Duration) -> io::Result<Vec<u8>> {
        let shared = &self.sidecar.shared;
        let (mut slot, _) = shared
            .transfer_ready
            .wait_timeout_while(shared.transfer.lock().map_err(poisoned)?, timeout, |slot| {
                slot.as_ref()
                    .is_some_and(|upload| upload.failure.is_none() && !upload.complete())
            })
            .map_err(poisoned)?;
        let upload = slot
            .take()
            .ok_or_else(|| io::Error::other("transfer reservation lost"))?;
        if let Some(reason) = upload.failure {
            return Err(io::Error::other(reason));
        }
        if !upload.complete() {
            return Err(io::Error::new(
                io::ErrorKind::TimedOut,
                "engine transfer did not complete",
            ));
        }
        Ok(upload.bytes)
    }
}

impl Drop for IncomingTransfer<'_> {
    fn drop(&mut self) {
        if let Ok(mut slot) = self.sidecar.shared.transfer.lock()
            && slot
                .as_ref()
                .is_some_and(|upload| upload.id == self.destination.id)
        {
            *slot = None;
        }
    }
}

fn poisoned<T>(_: std::sync::PoisonError<T>) -> io::Error {
    io::Error::other("connector transfer lock poisoned")
}

pub struct Upload {
    id: String,
    maximum: NonZeroUsize,
    total: Option<usize>,
    bytes: Vec<u8>,
    failure: Option<String>,
}

impl Upload {
    fn complete(&self) -> bool {
        self.total == Some(self.bytes.len())
    }
}

#[derive(Deserialize)]
#[serde(untagged)]
enum TransferMessage {
    Chunk(Chunk),
    Failed(Failure),
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Failure {
    id: String,
    error: String,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Chunk {
    id: String,
    total: usize,
    offset: usize,
    // Enforce FileHandle.ReadArray reads little-endian signed 32-bit words.
    words: Vec<i32>,
}

pub fn receive(shared: &Shared, body: &[u8]) -> Result<HttpResponse, ApiErr> {
    let message: TransferMessage = serde_json::from_slice(body)
        .map_err(|_| ApiErr::bad_request("invalid transfer message"))?;
    let id = match &message {
        TransferMessage::Chunk(chunk) => &chunk.id,
        TransferMessage::Failed(failure) => &failure.id,
    };
    let mut slot = shared
        .transfer
        .lock()
        .map_err(|_| ApiErr::internal("transfer lock poisoned"))?;
    let upload = slot
        .as_mut()
        .filter(|upload| &upload.id == id)
        .ok_or_else(|| ApiErr::not_found("no matching transfer"))?;
    let chunk = match message {
        TransferMessage::Failed(failure) => {
            if failure.error.is_empty() || failure.error.len() > 256 {
                return Err(ApiErr::bad_request("invalid producer failure message"));
            }
            if !upload.complete() && upload.failure.is_none() {
                upload.failure = Some(failure.error);
            }
            drop(slot);
            shared.transfer_ready.notify_one();
            return Ok(HttpResponse::json(200, b"{}".to_vec()));
        }
        TransferMessage::Chunk(chunk) => chunk,
    };
    if upload.failure.is_some() {
        return Err(ApiErr::bad_request("transfer already failed"));
    }
    if chunk.total > upload.maximum.get() {
        return Err(ApiErr::payload_too_large(
            "transfer exceeds its reserved byte limit",
        ));
    }
    let total = chunk.total;
    let offset = chunk.offset;
    let remaining = total
        .checked_sub(offset)
        .ok_or_else(|| ApiErr::bad_request("offset exceeds total"))?;
    if upload.total.is_some_and(|expected| expected != total)
        || offset > upload.bytes.len()
        || !offset.is_multiple_of(4)
    {
        return Err(ApiErr::bad_request("invalid transfer total or offset"));
    }
    if chunk.words.len() > remaining.div_ceil(4) || (chunk.words.is_empty() && total != 0) {
        return Err(ApiErr::bad_request("invalid transfer chunk length"));
    }
    let bytes: Vec<u8> = chunk
        .words
        .into_iter()
        .flat_map(i32::to_le_bytes)
        .take(remaining)
        .collect();
    let end = offset
        .checked_add(bytes.len())
        .ok_or_else(|| ApiErr::bad_request("chunk end overflows"))?;
    if offset == upload.bytes.len() {
        upload.bytes.extend_from_slice(&bytes);
        upload.total = Some(total);
    } else if upload.bytes.get(offset..end) != Some(bytes.as_slice()) {
        return Err(ApiErr::bad_request("conflicting transfer retransmission"));
    }
    let complete = upload.complete();
    drop(slot);
    if complete {
        shared.transfer_ready.notify_one();
    }
    Ok(HttpResponse::json(
        200,
        format!("{{\"received\":{end}}}").into_bytes(),
    ))
}
