use crate::flatbuffers::unsafe_tools::VerifiedFlatbufferMemory;
use crate::utils::Hash;
use std::collections::HashMap;

#[cfg(feature = "single-thread")]
pub(crate) type FilterDataContextRef = std::rc::Rc<FilterDataContext>;
#[cfg(not(feature = "single-thread"))]
pub(crate) type FilterDataContextRef = std::sync::Arc<FilterDataContext>;

// The struct is used to store the flatbuffer and supporting data
// for both network filter and cosmetic filters.
// Supposed to be stored via FilterDataContextRef to avoid copying the data.
pub(crate) struct FilterDataContext {
    pub(crate) memory: VerifiedFlatbufferMemory,
    pub(crate) unique_domains_hashes_map: HashMap<Hash, u32>,
    pub(crate) debug: bool,
}

impl FilterDataContext {
    pub(crate) fn new(memory: VerifiedFlatbufferMemory) -> FilterDataContextRef {
        #[cfg(not(feature = "single-thread"))]
        if memory.data().len() >= 64 * 1024 {
            return Self::shared(memory);
        }
        Self::build(memory)
    }

    // Only immutable, verified filter bytes and their derived domain index
    // are shared. Tags, regex caches and resources remain engine-local.
    #[cfg(not(feature = "single-thread"))]
    fn shared(memory: VerifiedFlatbufferMemory) -> FilterDataContextRef {
        use std::hash::{DefaultHasher, Hash as _, Hasher};
        use std::sync::{Mutex, Weak};

        static LIVE: Mutex<Vec<(u64, Weak<FilterDataContext>)>> = Mutex::new(Vec::new());
        let mut hash = DefaultHasher::new();
        memory.data().hash(&mut hash);
        let key = hash.finish();
        let mut live = LIVE.lock().unwrap_or_else(|err| err.into_inner());
        live.retain(|(_, weak)| weak.strong_count() != 0);
        for (fingerprint, weak) in live.iter() {
            if *fingerprint == key {
                if let Some(context) = weak.upgrade() {
                    if context.memory.data() == memory.data() {
                        return context;
                    }
                }
            }
        }
        let context = Self::build(memory);
        live.push((key, FilterDataContextRef::downgrade(&context)));
        context
    }

    fn build(memory: VerifiedFlatbufferMemory) -> FilterDataContextRef {
        // Reconstruct the unique_domains_hashes_map from the flatbuffer data
        let root = memory.root();
        let debug = root.debug();
        let mut unique_domains_hashes_map: HashMap<crate::utils::Hash, u32> = HashMap::new();
        for (index, hash) in root.unique_domains_hashes().iter().enumerate() {
            unique_domains_hashes_map.insert(hash, index as u32);
        }
        FilterDataContextRef::new(Self {
            memory,
            unique_domains_hashes_map,
            debug,
        })
    }
}
