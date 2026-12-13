// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
//! Zitter's bridge to Brave's adblock-rust (MPL-2.0, vendored unmodified in
//! third_party/rust/adblock with verified cache loading): parse filter lists, match requests, return
//! cosmetic selectors and check single rules the assistant proposes. Its
//! scriptlets and `$redirect` bodies are Zitter's own (adblock_resources.js).
//! Every call runs on whichever thread owns the engine; nothing here blocks.
use adblock::lists::{parse_filter, FilterSet, ParseOptions, ParsedLine};
use adblock::request::Request;
use adblock::resources::{MimeType, Resource, ResourceType};
use std::collections::{BTreeSet, HashSet};
use std::sync::atomic::{AtomicPtr, Ordering};

#[cxx::bridge(namespace = "zitter::adblock")]
mod ffi {
    // Hide and keep-visible selectors for one page. `procedural` holds rules
    // with an action (`:remove()`, `:style()`...) as adblock-rust's JSON; hide
    // selectors may carry procedural operators (`:has-text()`), which the page
    // script runs (content_blocking.js).
    struct CosmeticResources {
        hide_selectors: Vec<String>,
        procedural: Vec<String>,
        exceptions: Vec<String>,
        generichide: bool,
    }
    // A request's fate. `verdict`: 0 allow, 1 block, 2 a rule matched but an
    // exception lets it through. `redirect`: a data: URL to answer with instead.
    struct RequestCheck {
        verdict: u8,
        redirect: String,
    }
    // The main-world script for frames on `host` (or its subdomains).
    struct PageScript {
        host: String,
        script: String,
    }
    // One rule as the parser sees it. `kind`: 0 invalid, 1 network, 2 cosmetic,
    // 3 comment or empty line.
    struct RuleCheck {
        kind: u8,
        error: String,
    }
    extern "Rust" {
        type Engine;
        // Every list text (EasyList, EasyPrivacy, the profile's own rules) in one engine.
        fn new_engine(lists: &Vec<String>) -> Box<Engine>;
        fn new_cached_engine(lists: &Vec<String>, cached: &[u8], rebuilt: &mut Vec<u8>) -> Box<Engine>;
        fn rule_count(self: &Engine) -> usize;
        fn check_request(self: &Engine, url: &str, source_url: &str, request_type: &str) -> RequestCheck;
        fn cosmetic_resources(self: &Engine, url: &str) -> CosmeticResources;
        // The scriptlets of every host a `+js()` rule names, ready to run.
        fn page_scripts(self: &Engine) -> Vec<PageScript>;
        fn hidden_class_id_selectors(self: &Engine, classes: &Vec<String>, ids: &Vec<String>, exceptions: &Vec<String>) -> Vec<String>;
        fn check_rule(rule: &str) -> RuleCheck;
        // Whether `rule` only acts on pages of `site` (an eTLD+1, like "example.com").
        fn rule_in_scope(rule: &str, site: &str) -> bool;
        fn count_rules(list: &str) -> usize;
        // Zitter's own lists, by id: "zitter" (adblock_zitter_list.txt), stand-ins
        // for ad and analytics libraries the other lists block; "consent"
        // (adblock_consent_list.txt), consent walls hidden without consenting.
        // Empty for any other id.
        fn builtin_list(id: &str) -> String;
    }
}

/// eTLD+1 resolution comes from Chromium's registry_controlled_domains through
/// a plain C function pointer the browser registers at startup. Without it
/// (Rust unit tests), the last two labels are the domain.
type DomainFn = unsafe extern "C" fn(host: *const u8, len: usize, start: *mut usize, end: *mut usize);
static DOMAIN_FN: AtomicPtr<()> = AtomicPtr::new(std::ptr::null_mut());

#[unsafe(no_mangle)]
pub extern "C" fn zitter_adblock_set_domain_resolver(resolver: DomainFn) {
    DOMAIN_FN.store(resolver as *mut (), Ordering::Release);
}

struct Resolver;
impl adblock::url_parser::ResolvesDomain for Resolver {
    fn get_host_domain(&self, host: &str) -> (usize, usize) {
        let pointer = DOMAIN_FN.load(Ordering::Acquire);
        if !pointer.is_null() {
            let resolve: DomainFn = unsafe { std::mem::transmute(pointer) };
            let (mut start, mut end) = (0usize, host.len());
            unsafe { resolve(host.as_ptr(), host.len(), &mut start, &mut end) };
            if start <= end && end <= host.len() && host.is_char_boundary(start) && host.is_char_boundary(end) {
                return (start, end);
            }
            return (0, host.len());
        }
        let mut dots = host.rmatch_indices('.');
        match (dots.next(), dots.next()) {
            (Some(_), Some((second, _))) => (second + 1, host.len()),
            _ => (0, host.len()),
        }
    }
}
fn ensure_resolver() {
    static ONCE: std::sync::Once = std::sync::Once::new();
    ONCE.call_once(|| { let _ = adblock::url_parser::set_domain_resolver(Box::new(Resolver)); });
}

pub struct Engine {
    engine: adblock::Engine,
    rules: usize,
    // Hosts that `+js()` rules name, for page_scripts.
    script_hosts: BTreeSet<String>,
}

const RESOURCES: &str = include_str!("adblock_resources.js");
const BUILTIN_LIST: &str = include_str!("adblock_zitter_list.txt");
const CONSENT_LIST: &str = include_str!("adblock_consent_list.txt");

fn builtin_list(id: &str) -> String {
    match id {
        "zitter" => BUILTIN_LIST,
        "consent" => CONSENT_LIST,
        _ => "",
    }
    .to_string()
}

/// What `!#if` sees: Zitter reads uBlock Origin's syntax on desktop Chromium,
/// without HTML filtering. Everything else (mobile, Firefox, AdGuard, ABP) is false.
fn condition_true(token: &str) -> bool {
    matches!(token, "ext_ublock" | "env_chromium" | "cap_user_stylesheet" | "true")
}

fn evaluate(tokens: &[&str], at: &mut usize) -> bool {
    // or := and ('||' and)* ; and := unary ('&&' unary)* ; unary := '!' unary | '(' or ')' | name
    fn unary(tokens: &[&str], at: &mut usize) -> bool {
        match tokens.get(*at).copied() {
            Some("!") => { *at += 1; !unary(tokens, at) }
            Some("(") => { *at += 1; let value = evaluate(tokens, at); if tokens.get(*at) == Some(&")") { *at += 1; } value }
            Some(name) => { *at += 1; condition_true(name) }
            None => false,
        }
    }
    fn and(tokens: &[&str], at: &mut usize) -> bool {
        let mut value = unary(tokens, at);
        while tokens.get(*at) == Some(&"&&") { *at += 1; value &= unary(tokens, at); }
        value
    }
    let mut value = and(tokens, at);
    while tokens.get(*at) == Some(&"||") { *at += 1; value |= and(tokens, at); }
    value
}

/// Applies `!#if` / `!#else` / `!#endif` the way uBlock Origin does, dropping
/// the lines meant for other blockers or for mobile. adblock-rust treats them
/// as comments and would keep both branches.
fn preprocess(list: &str) -> String {
    let mut out = String::with_capacity(list.len());
    let mut stack: Vec<(bool, bool)> = Vec::new(); // (this branch on, parent on)
    let active = |stack: &Vec<(bool, bool)>| stack.last().map_or(true, |(on, parent)| *on && *parent);
    for line in list.lines() {
        let trimmed = line.trim();
        if let Some(expression) = trimmed.strip_prefix("!#if ") {
            let spaced = expression.replace("&&", " && ").replace("||", " || ").replace('!', " ! ").replace('(', " ( ").replace(')', " ) ");
            let tokens: Vec<&str> = spaced.split_whitespace().collect();
            let parent = active(&stack);
            stack.push((evaluate(&tokens, &mut 0), parent));
            continue;
        }
        if trimmed == "!#else" { if let Some(top) = stack.last_mut() { top.0 = !top.0; } continue; }
        if trimmed == "!#endif" { stack.pop(); continue; }
        if active(&stack) { out.push_str(line); out.push('\n'); }
    }
    out
}

fn base64(bytes: &[u8]) -> String {
    const TABLE: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(bytes.len().div_ceil(3) * 4);
    for chunk in bytes.chunks(3) {
        let n = (chunk[0] as u32) << 16 | (*chunk.get(1).unwrap_or(&0) as u32) << 8 | *chunk.get(2).unwrap_or(&0) as u32;
        for i in 0..4 {
            out.push(if i <= chunk.len() { TABLE[(n >> (18 - 6 * i) & 63) as usize] as char } else { '=' });
        }
    }
    out
}

fn mime(name: &str) -> MimeType {
    match name {
        "application/javascript" => MimeType::ApplicationJavascript,
        "application/json" => MimeType::ApplicationJson,
        "text/plain" => MimeType::TextPlain,
        "text/html" => MimeType::TextHtml,
        "text/css" => MimeType::TextCss,
        "image/gif" => MimeType::ImageGif,
        "image/png" => MimeType::ImagePng,
        _ => MimeType::Unknown,
    }
}

/// The `//@` sections of adblock_resources.js as adblock-rust resources.
fn resources() -> Vec<Resource> {
    let mut out = Vec::new();
    let mut sections = RESOURCES.split("\n//@ ").skip(1).peekable();
    while let Some(section) = sections.next() {
        let (head, body) = section.split_once('\n').unwrap_or((section, ""));
        let body = body.trim_end_matches('\n');
        let mut words = head.split_whitespace();
        let (Some(kind), Some(name)) = (words.next(), words.next()) else { continue };
        let rest: Vec<&str> = words.collect();
        let resource = match kind {
            "fn" => Resource { name: name.into(), aliases: vec![], kind: ResourceType::Mime(MimeType::FnJavascript),
                               content: base64(body.as_bytes()), dependencies: vec![], permission: Default::default() },
            "scriptlet" => {
                let needs = rest.iter().position(|w| *w == "needs").unwrap_or(rest.len());
                Resource { name: name.into(), aliases: rest[..needs].iter().map(|a| a.to_string()).collect(),
                           kind: ResourceType::Mime(MimeType::ApplicationJavascript), content: base64(body.as_bytes()),
                           dependencies: rest.get(needs + 1..).unwrap_or(&[]).iter().map(|d| d.to_string()).collect(),
                           permission: Default::default() }
            }
            "redirect" => {
                let (Some(kind), aliases) = (rest.first(), &rest[1.min(rest.len())..]) else { continue };
                let binary = aliases.first() == Some(&"base64");
                let aliases = if binary { &aliases[1..] } else { aliases };
                Resource { name: name.into(), aliases: aliases.iter().map(|a| a.to_string()).collect(), kind: ResourceType::Mime(mime(kind)),
                           content: if binary { body.trim().to_string() } else { base64(body.as_bytes()) },
                           dependencies: vec![], permission: Default::default() }
            }
            _ => continue,
        };
        out.push(resource);
    }
    out
}

/// Names (and aliases) of the scriptlets and of the redirect bodies Zitter ships.
fn resource_names(scriptlets: bool) -> Vec<String> {
    resources().into_iter().filter(|r| {
        let script = matches!(r.kind, ResourceType::Mime(MimeType::ApplicationJavascript)) && r.content.len() > 0 && !r.dependencies.is_empty();
        if scriptlets { script } else { !script && !matches!(r.kind, ResourceType::Mime(MimeType::FnJavascript)) }
    }).flat_map(|r| std::iter::once(r.name.clone()).chain(r.aliases.clone())).collect()
}

// The hostnames before `##+js(` (or `#@#+js(`) on each line.
fn script_hosts(list: &str, hosts: &mut BTreeSet<String>) {
    for line in list.lines() {
        let Some(at) = line.find("#+js(") else { continue };
        let Some(start) = line[..at].find('#') else { continue };
        for host in line[..start].split(',') {
            let host = host.trim().trim_start_matches('~').to_ascii_lowercase();
            if !host.is_empty() && !host.ends_with(".*") && host.contains('.') { hosts.insert(host); }
        }
    }
}

fn new_engine(lists: &Vec<String>) -> Box<Engine> {
    build_engine(lists, None, None)
}

fn new_cached_engine(lists: &Vec<String>, cached: &[u8], rebuilt: &mut Vec<u8>) -> Box<Engine> {
    ensure_resolver();
    let mut engine = adblock::Engine::default();
    let restored = !cached.is_empty() && engine.deserialize_verified(cached).is_ok();
    build_engine(lists, restored.then_some(engine), Some(rebuilt))
}

fn build_engine(
    lists: &[String],
    cached: Option<adblock::Engine>,
    rebuilt: Option<&mut Vec<u8>>,
) -> Box<Engine> {
    ensure_resolver();
    let mut set = cached.is_none().then(|| FilterSet::new(false));
    let mut rules = 0;
    let mut hosts = BTreeSet::new();
    for list in lists {
        rules += count_rules(list);
        let list = preprocess(list);
        script_hosts(&list, &mut hosts);
        if let Some(set) = &mut set {
            set.add_filter_list(list, ParseOptions::default());
        }
    }
    let mut engine = match cached {
        Some(engine) => engine,
        None => {
            let engine = adblock::Engine::new_with_filter_set(set.unwrap());
            if let Some(rebuilt) = rebuilt {
                *rebuilt = engine.serialize();
            }
            engine
        }
    };
    engine.use_resources(resources());
    Box::new(Engine { engine, rules, script_hosts: hosts })
}

impl Engine {
    fn rule_count(&self) -> usize { self.rules }
    fn check_request(&self, url: &str, source_url: &str, request_type: &str) -> ffi::RequestCheck {
        let Ok(request) = Request::new(url, source_url, request_type, "GET") else { return ffi::RequestCheck { verdict: 0, redirect: String::new() } };
        let result = self.engine.check_network_request(&request);
        // A redirect alone does not block: `$redirect-rule` only applies when
        // another rule blocks the request (`$redirect` blocks through its own filter).
        let blocked = result.should_block();
        let verdict = if blocked { 1 } else if result.filter.is_some() || result.exception.is_some() { 2 } else { 0 };
        ffi::RequestCheck { verdict, redirect: if blocked { result.redirect.unwrap_or_default() } else { String::new() } }
    }
    fn page_scripts(&self) -> Vec<ffi::PageScript> {
        self.script_hosts.iter().filter_map(|host| {
            let script = self.engine.url_injected_script(&format!("https://{host}/"));
            // One closure, so the helpers never become the page's globals.
            (!script.trim().is_empty()).then(|| ffi::PageScript { host: host.clone(), script: format!("(function () {{\n{script}\n}})();") })
        }).collect()
    }
    fn cosmetic_resources(&self, url: &str) -> ffi::CosmeticResources {
        let resources = self.engine.url_cosmetic_resources(url);
        let mut hide: Vec<String> = resources.hide_selectors.into_iter().collect();
        hide.sort();
        let mut procedural: Vec<String> = resources.procedural_actions.into_iter().collect();
        procedural.sort();
        let mut exceptions: Vec<String> = resources.exceptions.into_iter().collect();
        exceptions.sort();
        ffi::CosmeticResources { hide_selectors: hide, procedural, exceptions, generichide: resources.generichide }
    }
    fn hidden_class_id_selectors(&self, classes: &Vec<String>, ids: &Vec<String>, exceptions: &Vec<String>) -> Vec<String> {
        let exceptions: HashSet<String> = exceptions.iter().cloned().collect();
        let mut selectors = self.engine.hidden_class_id_selectors(classes, ids, &exceptions);
        selectors.sort();
        selectors
    }
}

fn is_comment(line: &str) -> bool {
    let line = line.trim();
    line.is_empty() || line.starts_with('!') || (line.starts_with('[') && line.ends_with(']'))
}

fn check_rule(rule: &str) -> ffi::RuleCheck {
    ensure_resolver();
    if is_comment(rule) { return ffi::RuleCheck { kind: 3, error: String::new() }; }
    if rule.contains('\n') || rule.contains('\r') {
        return ffi::RuleCheck { kind: 0, error: "one rule per line".into() };
    }
    match parse_filter(rule, false, ParseOptions::default()) {
        Ok(ParsedLine::Network(_)) => {
            // `$redirect=` and `$redirect-rule=` need a body Zitter ships.
            if let Some((_, options)) = rule.rsplit_once('$') {
                for option in options.split(',') {
                    let Some(name) = option.trim().strip_prefix("redirect=").or_else(|| option.trim().strip_prefix("redirect-rule=")) else { continue };
                    let name = name.split(':').next().unwrap_or("");
                    if !resource_names(false).iter().any(|n| n == name) {
                        return ffi::RuleCheck { kind: 0, error: format!("no redirect resource named {name:?}; Zitter has: {}", resource_names(false).join(", ")) };
                    }
                }
            }
            ffi::RuleCheck { kind: 1, error: String::new() }
        }
        Ok(ParsedLine::Cosmetic(filter)) => {
            // Scriptlets run only when Zitter ships one by that name
            // (adblock_resources.js); an unknown name would silently do nothing.
            // Procedural operators and actions run in Zitter's own page script,
            // which checks them in full.
            if filter.mask.contains(adblock::filters::cosmetic::CosmeticFilterMask::SCRIPT_INJECT) || rule.contains("#+js(") {
                let call = rule.split_once("+js(").map(|(_, call)| call).unwrap_or("");
                let name = call.split([',', ')']).next().unwrap_or("").trim().trim_matches(|c| c == '"' || c == '\'');
                let names = resource_names(true);
                if name.is_empty() || !(names.iter().any(|n| n == name) || names.iter().any(|n| *n == format!("{name}.js"))) {
                    return ffi::RuleCheck { kind: 0, error: format!("no scriptlet named {name:?}; Zitter has: {}",
                        resources().iter().filter(|r| !r.dependencies.is_empty()).map(|r| r.name.trim_end_matches(".js").to_string()).collect::<Vec<_>>().join(", ")) };
                }
                return ffi::RuleCheck { kind: 2, error: String::new() };
            }
            if let Some(error) = selector_problem(&rule[rule.find('#').unwrap_or(0)..]) {
                return ffi::RuleCheck { kind: 0, error };
            }
            ffi::RuleCheck { kind: 2, error: String::new() }
        }
        Err(error) => ffi::RuleCheck { kind: 0, error: error.to_string() },
    }
}

// Operators content_blocking.js does not run; every other one it checks itself.
const UNSUPPORTED: &[&str] = &["watch-attr", "others", "shadow", "matches-prop", "matches-media", "nth-ancestor", "properties", "-abp-properties", "spath"];

// What is wrong with the part of a cosmetic rule after its first `#`: unbalanced
// brackets or quotes, or an operator Zitter does not run.
fn selector_problem(after_hash: &str) -> Option<String> {
    let (mut round, mut square, mut quote) = (0i32, 0i32, None::<char>);
    let mut chars = after_hash.char_indices().peekable();
    while let Some((at, c)) = chars.next() {
        if c == '\\' { chars.next(); continue; }
        if let Some(q) = quote { if c == q { quote = None; } continue; }
        match c {
            // Quotes count only in attribute values: `:has-text(Don't)` is fine.
            '"' | '\'' if square > 0 => quote = Some(c),
            '(' => round += 1,
            ')' => round -= 1,
            '[' => square += 1,
            ']' => square -= 1,
            ':' => {
                let name: String = after_hash[at + 1..].chars().take_while(|c| c.is_ascii_alphanumeric() || *c == '-').collect();
                if UNSUPPORTED.contains(&name.as_str()) && after_hash[at + 1 + name.len()..].starts_with('(') {
                    return Some(format!(":{name}() is not supported"));
                }
            }
            _ => {}
        }
        if round < 0 || square < 0 { return Some("unbalanced brackets".into()); }
    }
    if round != 0 || square != 0 || quote.is_some() { return Some("unbalanced brackets or quotes".into()); }
    None
}

fn within(host: &str, site: &str) -> bool {
    let host = host.trim().trim_end_matches('.').to_ascii_lowercase();
    let site = site.trim().trim_end_matches('.').to_ascii_lowercase();
    !site.is_empty() && (host == site || host.ends_with(&format!(".{site}")))
}

// The rule names only `site` (or its subdomains) as where it applies: a
// cosmetic rule's hostnames, a network rule's `domain=` option, or the host of
// a `||host` pattern. Negated entries (`~sub.example.com`) only narrow a rule.
fn rule_in_scope(rule: &str, site: &str) -> bool {
    let rule = rule.trim();
    if check_rule(rule).kind == 0 || is_comment(rule) { return false; }
    for separator in ["#@#", "##"] {
        if let Some(at) = rule.find(separator) {
            let domains: Vec<&str> = rule[..at].split(',').map(str::trim).filter(|d| !d.is_empty()).collect();
            let positive: Vec<&str> = domains.iter().copied().filter(|d| !d.starts_with('~')).collect();
            return !positive.is_empty() && positive.iter().all(|d| within(d, site))
                && domains.iter().filter_map(|d| d.strip_prefix('~')).all(|d| within(d, site));
        }
    }
    let body = rule.strip_prefix("@@").unwrap_or(rule);
    let (pattern, options) = match body.rfind('$') {
        Some(at) if !body[at + 1..].contains('/') => (&body[..at], &body[at + 1..]),
        _ => (body, ""),
    };
    for option in options.split(',') {
        let option = option.trim();
        if let Some(list) = option.strip_prefix("domain=").or_else(|| option.strip_prefix("from=")) {
            let entries: Vec<&str> = list.split('|').map(str::trim).filter(|d| !d.is_empty()).collect();
            let positive: Vec<&str> = entries.iter().copied().filter(|d| !d.starts_with('~')).collect();
            return !positive.is_empty() && positive.iter().all(|d| within(d, site));
        }
    }
    if let Some(rest) = pattern.strip_prefix("||") {
        let end = rest.find(|c: char| matches!(c, '^' | '/' | '*' | ':' | '|' | '?')).unwrap_or(rest.len());
        return end > 0 && within(&rest[..end], site);
    }
    false
}

fn count_rules(list: &str) -> usize {
    list.lines().filter(|line| !is_comment(line)).count()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn engine(rules: &str) -> Box<Engine> { new_engine(&vec![rules.to_string()]) }

    #[test]
    fn blocks_network_rules_by_type_and_party() {
        let e = engine("||ads.example^\n||tracker.test^$third-party\n/banner/*$image\n@@||ads.example/allowed.js");
        assert_eq!(e.check_request("https://ads.example/a.js", "https://news.test/", "script").verdict, 1);
        assert_eq!(e.check_request("https://ads.example/allowed.js", "https://news.test/", "script").verdict, 2);
        assert_eq!(e.check_request("https://tracker.test/p.gif", "https://news.test/", "image").verdict, 1);
        assert_eq!(e.check_request("https://tracker.test/p.gif", "https://www.tracker.test/", "image").verdict, 0);
        assert_eq!(e.check_request("https://cdn.test/banner/1.png", "https://news.test/", "image").verdict, 1);
        assert_eq!(e.check_request("https://cdn.test/banner/1.js", "https://news.test/", "script").verdict, 0);
        assert_eq!(e.check_request("https://news.test/app.js", "https://news.test/", "script").verdict, 0);
        assert_eq!(e.rule_count(), 4);
    }

    #[test]
    fn important_wins_over_exceptions() {
        let e = engine("||ads.example^$important\n@@||ads.example^");
        assert_eq!(e.check_request("https://ads.example/x.js", "https://news.test/", "script").verdict, 1);
    }

    #[test]
    fn several_lists_share_one_engine() {
        let e = new_engine(&vec!["||one.test^".into(), "||two.test^\n! comment".into()]);
        assert_eq!(e.check_request("https://two.test/x", "https://site.test/", "script").verdict, 1);
        assert_eq!(e.check_request("https://one.test/x", "https://site.test/", "script").verdict, 1);
        assert_eq!(e.rule_count(), 2);
    }

    #[test]
    fn returns_specific_and_generic_cosmetic_rules() {
        let e = engine("news.test##.sponsored\n##.ad-banner\n##div#top-ad\nnews.test#@#.ad-banner\nother.test##.promo");
        let page = e.cosmetic_resources("https://www.news.test/article");
        // Generic rules that are more than one class or ID come with every page.
        assert_eq!(page.hide_selectors, vec![".sponsored".to_string(), "div#top-ad".to_string()]);
        assert!(!page.generichide);
        let generic = e.hidden_class_id_selectors(&vec!["ad-banner".into(), "x".into()], &vec![], &page.exceptions);
        assert!(generic.is_empty());
        let elsewhere = e.cosmetic_resources("https://plain.test/");
        assert_eq!(elsewhere.hide_selectors, vec!["div#top-ad".to_string()]);
        let generic = e.hidden_class_id_selectors(&vec!["ad-banner".into()], &vec![], &elsewhere.exceptions);
        assert_eq!(generic, vec![".ad-banner".to_string()]);
    }

    #[test]
    fn passes_procedural_and_action_rules_to_the_page() {
        let e = engine("news.test##span:has-text(/^REKLAMA$/):upward(2)\nnews.test##.wall:remove()\nnews.test#?#div:-abp-has(.ad)");
        let page = e.cosmetic_resources("https://news.test/");
        // Without css-validation a procedural selector stays one string.
        assert!(page.hide_selectors.contains(&"span:has-text(/^REKLAMA$/):upward(2)".to_string()), "{:?}", page.hide_selectors);
        assert!(page.hide_selectors.contains(&"div:-abp-has(.ad)".to_string()), "{:?}", page.hide_selectors);
        assert_eq!(page.procedural.len(), 1);
        assert!(page.procedural[0].contains(r#""type":"remove""#) && page.procedural[0].contains(".wall"), "{}", page.procedural[0]);
    }

    #[test]
    fn ships_scriptlets_and_redirects() {
        let all = resources();
        assert!(all.len() > 20);
        assert!(all.iter().any(|r| r.name == "googletagservices_gpt.js"));
        let e = engine("example.com##+js(set-constant, canRunAds, true)\n||ads.test^$script,redirect=noop.js\n||ads.test/pixel.gif$image,redirect=1x1.gif");
        let scripts = e.page_scripts();
        assert_eq!(scripts.len(), 1);
        assert_eq!(scripts[0].host, "example.com");
        assert!(scripts[0].script.contains("function zitterSafe") && scripts[0].script.contains(r#"setConstant("canRunAds", "true")"#), "{}", scripts[0].script);
        let script = e.check_request("https://ads.test/a.js", "https://news.test/", "script");
        assert_eq!(script.verdict, 1);
        assert!(script.redirect.starts_with("data:application/javascript;base64,"), "{}", script.redirect);
        let image = e.check_request("https://ads.test/pixel.gif", "https://news.test/", "image");
        assert_eq!(image.redirect, "data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAICRAEAOw==");
        assert_eq!(e.check_request("https://ads.test/other.css", "https://news.test/", "stylesheet").redirect, "");
        assert_eq!(base64(b"Ma"), "TWE=");
    }

    #[test]
    fn startup_scripts_match_document_rules_and_exceptions() {
        let e = engine("##div.sponsored\nexample.com##+js(set-constant, canRunAds, true)\n\
                        except.example.com#@#+js(set-constant, canRunAds, true)\n\
                        @@||allowed.example.com^$generichide");
        for host in ["example.com", "allowed.example.com", "except.example.com", "other.test"] {
            let url = format!("https://{host}/");
            let script = e.engine.url_injected_script(&url);
            assert_eq!(script, e.engine.url_cosmetic_resources(&url).injected_script);
            assert_eq!(script.is_empty(), matches!(host, "except.example.com" | "other.test"));
        }
    }

    #[test]
    fn emits_scriptlets_for_loopback_ip() {
        let e = engine("127.0.0.1##+js(set-constant, zitterScriptletProbe, true)");
        let scripts = e.page_scripts();
        assert_eq!(scripts.len(), 1);
        assert_eq!(scripts[0].host, "127.0.0.1");
        assert!(scripts[0].script.contains(r#"setConstant("zitterScriptletProbe", "true")"#));
    }

    #[test]
    fn resolves_cosmetic_rules_for_loopback_ip() {
        let e = engine("127.0.0.1##.site-ad\n127.0.0.1##.procedural-ad:has-text(Probe sponsored)\n127.0.0.1##.action-ad:remove()\n##.generic-ad\n##.exempt-ad\n127.0.0.1#@#.exempt-ad");
        let page = e.cosmetic_resources("http://127.0.0.1:8080/scriptlets");
        assert!(page.hide_selectors.contains(&".site-ad".to_string()));
        assert!(page.hide_selectors.contains(&".procedural-ad:has-text(Probe sponsored)".to_string()));
        assert!(page.procedural.iter().any(|rule| rule.contains(".action-ad")));
        let generic = e.hidden_class_id_selectors(
            &vec!["generic-ad".to_string(), "exempt-ad".to_string()],
            &vec![], &page.exceptions,
        );
        assert_eq!(generic, vec![".generic-ad"]);
    }

    #[test]
    fn preprocesses_ublock_conditions() {
        let list = "a.test##.one\n!#if env_mobile\na.test##.mobile\n!#else\na.test##.desktop\n!#endif\n!#if !ext_ublock\na.test##.other\n!#endif\n!#if (ext_ublock && !adguard) || env_firefox\na.test##.ours\n!#if cap_html_filtering\na.test##^script\n!#endif\n!#endif";
        assert_eq!(preprocess(list), "a.test##.one\na.test##.desktop\na.test##.ours\n");
    }

    #[test]
    fn consent_list_hides_walls_without_consenting() {
        let list = builtin_list("consent");
        let rules: Vec<&str> = list.lines().filter(|l| !is_comment(l)).collect();
        assert!(!rules.is_empty());
        assert!(rules.iter().all(|l| check_rule(l).kind != 0), "every line is a valid rule");
        // Hiding only: no scriptlet may click or store a consent value.
        assert!(rules.iter().all(|l| !l.contains("##+js(") && !l.contains("$")), "cosmetic rules only");
        let e = new_engine(&vec![list.clone()]);
        let wp = e.cosmetic_resources("https://wiadomosci.wp.pl/a-1");
        assert!(wp.hide_selectors.iter().any(|s| s.contains("holding.wp.pl")), "{:?}", wp.hide_selectors);
        assert_eq!(wp.procedural.iter().filter(|p| p.contains("\"style\"") || p.contains(":style")).count(), 2,
                   "{:?}", wp.procedural);
        let other = e.cosmetic_resources("https://news.test/");
        assert!(other.hide_selectors.is_empty() && other.procedural.is_empty());
        assert!(builtin_list("unknown").is_empty());
    }

    #[test]
    fn builtin_list_redirects_what_other_lists_block() {
        let list = builtin_list("zitter");
        assert!(list.lines().filter(|l| !is_comment(l)).all(|l| check_rule(l).kind != 0), "every line is a valid rule");
        // Alone it blocks nothing; with a list that blocks adsbygoogle, the page gets the stand-in.
        let alone = new_engine(&vec![list.clone()]);
        let url = "https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js";
        assert_eq!(alone.check_request(url, "https://news.test/", "script").verdict, 0);
        let both = new_engine(&vec!["||pagead2.googlesyndication.com^".into(), list]);
        let check = both.check_request(url, "https://news.test/", "script");
        assert_eq!(check.verdict, 1);
        assert!(check.redirect.starts_with("data:application/javascript;base64,"));
    }

    #[test]
    fn adblock_analytics_stand_ins_apply_across_sites() {
        let list = builtin_list("zitter");
        let alone = new_engine(&vec![list.clone()]);
        let e = new_engine(&vec!["||adblockanalytics.com^".into(), list]);
        let probes = [
            ("https://www.adblockanalytics.com/google-adsense.js", "script", "application/javascript"),
            ("https://adsserver.adblockanalytics.com/", "script", "application/javascript"),
            ("https://www.adblockanalytics.com/ad-choices.png?0.1", "image", "image/png"),
        ];
        for site in ["https://www.detectadblock.com/", "https://news.test/"] {
            for (url, kind, mime) in probes {
                let probe = e.check_request(url, site, kind);
                assert_eq!(probe.verdict, 1, "{url}");
                assert!(probe.redirect.starts_with(&format!("data:{mime};base64,")), "{url}");
                assert_eq!(alone.check_request(url, site, kind).verdict, 0, "{url}");
            }
        }
        let unrelated = e.check_request(
            "https://adsserver.adblockanalytics.com/unrelated.js", "https://news.test/", "script");
        assert_eq!(unrelated.verdict, 1);
        assert!(unrelated.redirect.is_empty());
    }

    #[test]
    fn detectadblock_google_probes_and_bait_exceptions_are_site_scoped() {
        let site = "https://www.detectadblock.com/";
        let other = "https://news.test/";
        let filters = "||googlesyndication.com^\n||doubleclick.net^\n\
                       ##.ad-banner-728x90\n##.AdvertContainer\n##.ad-container-300x250\n##.SponsoredLinksModule";
        let e = new_engine(&vec![filters.into(), builtin_list("zitter")]);
        let probes = [
            ("https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js", "xmlhttprequest", "text/plain"),
            ("https://securepubads.g.doubleclick.net/tag/js/gpt.js", "xmlhttprequest", "text/plain"),
        ];
        for (url, kind, mime) in probes {
            let probe = e.check_request(url, site, kind);
            assert_eq!(probe.verdict, 1, "{url}");
            assert!(probe.redirect.starts_with(&format!("data:{mime};base64,")), "{url}");
            let outside = e.check_request(url, other, kind);
            assert_eq!(outside.verdict, 1, "{url}");
            assert!(outside.redirect.is_empty(), "{url}");
        }
        let bait = ["ad-banner-728x90", "AdvertContainer", "ad-container-300x250", "SponsoredLinksModule"]
            .map(String::from).to_vec();
        let hidden = |page| e.hidden_class_id_selectors(&bait, &vec![], &e.cosmetic_resources(page).exceptions);
        assert!(hidden(site).is_empty());
        assert_eq!(hidden(other).len(), bait.len());
    }

    #[test]
    fn generichide_turns_generic_rules_off() {
        let e = engine("##.ad-banner\n@@||news.test^$generichide");
        assert!(e.cosmetic_resources("https://news.test/").generichide);
        assert!(!e.cosmetic_resources("https://other.test/").generichide);
    }

    #[test]
    fn checks_single_rules() {
        assert_eq!(check_rule("||ads.example^$script").kind, 1);
        assert_eq!(check_rule("example.com##.ad").kind, 2);
        assert_eq!(check_rule("! a comment").kind, 3);
        assert_eq!(check_rule("example.com##+js(trusted-set-constant, x, 1)").kind, 0);
        assert_eq!(check_rule("example.com##+js(set-constant, canRunAds, true)").kind, 2);
        assert_eq!(check_rule("example.com##+js(aopr, detectAdBlock)").kind, 2);
        assert_eq!(check_rule("||ads.example^$script,redirect=noop.js").kind, 1);
        assert_eq!(check_rule("||ads.example^$script,redirect=nosuch.js").kind, 0);
        assert_eq!(check_rule("example.com#?#div:has-text(Ad)").kind, 2);
        assert_eq!(check_rule("example.com##span:has-text(/^REKLAMA$/):upward(2)").kind, 2);
        assert_eq!(check_rule("example.com##body:style(overflow: auto)").kind, 2);
        assert_eq!(check_rule("example.com##.wall:remove()").kind, 2);
        assert_eq!(check_rule("example.com##div:has-text(Ad").kind, 0);
        assert_eq!(check_rule("example.com##div:watch-attr(class)").kind, 0);
        assert_eq!(check_rule("||a.test^\n||b.test^").kind, 0);
        let bad = check_rule("||ads.example^$unknownoption");
        assert_eq!(bad.kind, 0);
        assert!(!bad.error.is_empty());
    }

    #[test]
    fn keeps_assistant_rules_on_their_site() {
        assert!(rule_in_scope("example.com##.ad", "example.com"));
        assert!(rule_in_scope("news.example.com,example.com##.ad", "example.com"));
        assert!(rule_in_scope("example.com#@#.ad", "example.com"));
        assert!(!rule_in_scope("##.ad", "example.com"));
        assert!(!rule_in_scope("example.com,other.com##.ad", "example.com"));
        assert!(!rule_in_scope("~example.com##.ad", "example.com"));
        assert!(rule_in_scope("||ads.net^$domain=example.com", "example.com"));
        assert!(rule_in_scope("||ads.net^$script,domain=www.example.com|example.com", "example.com"));
        assert!(!rule_in_scope("||ads.net^$domain=example.com|other.com", "example.com"));
        assert!(!rule_in_scope("||ads.net^", "example.com"));
        assert!(rule_in_scope("||example.com/ads/*", "example.com"));
        assert!(rule_in_scope("||static.example.com^$image", "example.com"));
        assert!(!rule_in_scope("||notexample.com^", "example.com"));
        assert!(!rule_in_scope("/ads/*", "example.com"));
        assert!(!rule_in_scope("! comment", "example.com"));
    }
}
