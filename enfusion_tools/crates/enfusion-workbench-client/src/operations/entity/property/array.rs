//! Object arrays and object classes in the World Editor.

use super::*;

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "listed")]
pub struct EntityArrayItems {
    pub id: String,
    pub total: usize,
    #[serde(default)]
    pub items: Vec<ArrayItem>,
}

#[derive(Debug, Deserialize, Serialize)]
pub struct ArrayItem {
    pub index: usize,
    #[serde(rename(deserialize = "className"))]
    pub class_name: Option<String>,
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum EntityArrayEdited {
    Added {
        id: String,
        index: usize,
        class_name: String,
        total: usize,
    },
    Removed {
        id: String,
        index: usize,
        class_name: Option<String>,
        total: usize,
    },
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum EntityClassEdited {
    Already { id: String, class_name: String },
    ClassSet { id: String, class_name: String },
}

#[derive(Clone, Copy, Serialize)]
struct ArrayItems<'a> {
    #[serde(flatten)]
    key: &'a EntityPropertyKey,
    offset: usize,
}

impl Read for ArrayItems<'_> {
    const HANDLER: &'static str = "EWC_EntityArrayItems";
    type Request = Self;
    type Reply = EntityArrayItems;

    fn request(&self) -> Self {
        *self
    }
}

impl EntityArrayItems {
    fn shows_replacement(
        &self,
        range: std::ops::Range<usize>,
        class: Option<&str>,
        after: &Self,
    ) -> bool {
        let (Some(prefix), Some(suffix)) =
            (self.items.get(..range.start), self.items.get(range.end..))
        else {
            return false;
        };
        self.id == after.id
            && prefix
                .iter()
                .map(ArrayItem::class)
                .chain(class.map(Some))
                .chain(suffix.iter().map(ArrayItem::class))
                .eq(after.items.iter().map(ArrayItem::class))
    }
}

impl ArrayItem {
    fn class(&self) -> Option<&str> {
        self.class_name.as_deref()
    }
}

impl MemberView for EntityArrayItems {
    async fn observe(
        evidence: &Evidence<'_>,
        key: &EntityPropertyKey,
    ) -> Result<Outcome<Self>, CallErr> {
        let mut read = ArrayItems { key, offset: 0 };
        let mut rows = Vec::new();
        let mut total = None;
        loop {
            let mut page = match evidence.read(&read).await? {
                Outcome::Done(page) => page,
                Outcome::NotDone(ended) => return Ok(Outcome::NotDone(ended)),
            };
            if page.id != key.id
                || total.is_some_and(|count| count != page.total)
                || !page
                    .items
                    .iter()
                    .zip(read.offset..)
                    .all(|(row, index)| row.index == index)
                || (page.items.is_empty() && read.offset < page.total)
            {
                return Ok(Outcome::NotDone(NotDone::Unresolved {
                    reason: "Array pages do not describe one ordered array".into(),
                }));
            }
            rows.append(&mut page.items);
            if rows.len() == page.total {
                page.items = rows;
                return Ok(Outcome::Done(page));
            }
            if rows.len() > page.total {
                return Ok(Outcome::NotDone(NotDone::Unresolved {
                    reason: "Array read returned more items than its count".into(),
                }));
            }
            total = Some(page.total);
            read.offset = rows.len();
        }
    }
}

#[derive(Clone, Copy, Serialize)]
#[serde(rename_all = "camelCase")]
struct AddItem<'a> {
    class_name: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    index: Option<usize>,
}

impl MemberAction for AddItem<'_> {
    const HANDLER: &'static str = "EWC_EntityArrayAdd";
    type View = EntityArrayItems;
    type Done = EntityArrayEdited;

    fn plan(&self, before: EntityArrayItems) -> Planned<EntityArrayItems, EntityArrayEdited> {
        if self.index.is_some_and(|index| index > before.total) {
            return refused(
                "invalid-request",
                "The insertion index is beyond the end of the array",
            );
        }
        Planned::Send(before)
    }

    fn verify(
        &self,
        before: &EntityArrayItems,
        after: EntityArrayItems,
    ) -> Result<EntityArrayEdited, String> {
        let index = self.index.unwrap_or(before.total);
        if !before.shows_replacement(index..index, Some(self.class_name), &after) {
            return Err(format!(
                "The array does not show an insertion of '{}' at {index}",
                self.class_name
            ));
        }
        Ok(EntityArrayEdited::Added {
            id: after.id,
            index,
            class_name: self.class_name.into(),
            total: after.total,
        })
    }
}

#[derive(Clone, Copy, Serialize)]
struct RemoveItem {
    index: usize,
}

impl MemberAction for RemoveItem {
    const HANDLER: &'static str = "EWC_EntityArrayRemove";
    type View = EntityArrayItems;
    type Done = EntityArrayEdited;

    fn plan(&self, before: EntityArrayItems) -> Planned<EntityArrayItems, EntityArrayEdited> {
        if self.index >= before.total {
            return refused("invalid-request", "The removal index is outside the array");
        }
        Planned::Send(before)
    }

    fn verify(
        &self,
        before: &EntityArrayItems,
        after: EntityArrayItems,
    ) -> Result<EntityArrayEdited, String> {
        let index = self.index;
        if !before.shows_replacement(index..index.saturating_add(1), None, &after) {
            return Err(format!("The array does not show removal of item {index}"));
        }
        Ok(EntityArrayEdited::Removed {
            id: after.id,
            index,
            class_name: before
                .items
                .get(index)
                .and_then(|row| row.class_name.clone()),
            total: after.total,
        })
    }
}

fn refused<V, D>(code: &str, message: &str) -> Planned<V, D> {
    Planned::NotDone(NotDone::Refused {
        code: code.into(),
        message: message.into(),
    })
}

#[derive(Clone, Copy, Serialize)]
#[serde(rename_all = "camelCase")]
struct ObjectClass<'a> {
    class_name: &'a str,
}

impl MemberAction for ObjectClass<'_> {
    const HANDLER: &'static str = "EWC_EntityObjectClassSet";
    type View = EntityProperty;
    type Done = EntityClassEdited;

    fn plan(&self, before: EntityProperty) -> Planned<EntityProperty, EntityClassEdited> {
        if before.property.type_name == "object"
            && before.property.value.as_deref() == Some(self.class_name)
        {
            Planned::Already(EntityClassEdited::Already {
                id: before.id,
                class_name: self.class_name.into(),
            })
        } else {
            Planned::Send(before)
        }
    }

    fn verify(
        &self,
        _: &EntityProperty,
        after: EntityProperty,
    ) -> Result<EntityClassEdited, String> {
        if after.property.type_name == "object"
            && after.property.value.as_deref() == Some(self.class_name)
        {
            Ok(EntityClassEdited::ClassSet {
                id: after.id,
                class_name: self.class_name.into(),
            })
        } else {
            Err(format!(
                "The object does not have class '{}'",
                self.class_name
            ))
        }
    }
}

#[derive(Clone, Copy, Serialize)]
#[serde(rename_all = "camelCase")]
struct ItemClass<'a> {
    class_name: &'a str,
    index: usize,
}

impl MemberAction for ItemClass<'_> {
    const HANDLER: &'static str = "EWC_EntityObjectClassSet";
    type View = EntityArrayItems;
    type Done = EntityClassEdited;

    fn plan(&self, before: EntityArrayItems) -> Planned<EntityArrayItems, EntityClassEdited> {
        let Some(item) = before.items.get(self.index) else {
            return refused(
                "invalid-request",
                "The class change index is outside the array",
            );
        };
        if item.class() == Some(self.class_name) {
            Planned::Already(EntityClassEdited::Already {
                id: before.id,
                class_name: self.class_name.into(),
            })
        } else {
            Planned::Send(before)
        }
    }

    fn verify(
        &self,
        before: &EntityArrayItems,
        after: EntityArrayItems,
    ) -> Result<EntityClassEdited, String> {
        if before.shows_replacement(
            self.index..self.index.saturating_add(1),
            Some(self.class_name),
            &after,
        ) {
            Ok(EntityClassEdited::ClassSet {
                id: after.id,
                class_name: self.class_name.into(),
            })
        } else {
            Err(format!(
                "The array does not show '{}' at index {}",
                self.class_name, self.index
            ))
        }
    }
}

impl WorkbenchInspection<'_> {
    /// List the first 256 items and count the complete array.
    pub async fn entity_array_items(
        &self,
        key: &EntityPropertyKey,
    ) -> Result<Outcome<EntityArrayItems>, CallErr> {
        self.read(&ArrayItems { key, offset: 0 }).await
    }

    pub async fn entity_array_add(
        &self,
        key: &EntityPropertyKey,
        class_name: &str,
        index: Option<usize>,
    ) -> Result<Outcome<EntityArrayEdited>, ChangeErr> {
        self.change(&MemberEdit {
            key,
            action: AddItem { class_name, index },
        })
        .await
    }

    pub async fn entity_array_remove(
        &self,
        key: &EntityPropertyKey,
        index: usize,
    ) -> Result<Outcome<EntityArrayEdited>, ChangeErr> {
        self.change(&MemberEdit {
            key,
            action: RemoveItem { index },
        })
        .await
    }

    pub async fn entity_object_class_set(
        &self,
        key: &EntityPropertyKey,
        class_name: &str,
        index: Option<usize>,
    ) -> Result<Outcome<EntityClassEdited>, ChangeErr> {
        if let Some(index) = index {
            self.change(&MemberEdit {
                key,
                action: ItemClass { class_name, index },
            })
            .await
        } else {
            self.change(&MemberEdit {
                key,
                action: ObjectClass { class_name },
            })
            .await
        }
    }
}
