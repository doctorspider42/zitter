# Network settings Zitter inherits from Content

Chrome configures these fields in `SystemNetworkContextManager` and
`ProfileNetworkContextService`. Zitter has neither, so a field nobody sets keeps
Content's default, and nothing reports it. Every field of `NetworkContextParams`
and `NetworkContextFilePaths` therefore has a row here.

`tools/check_content_defaults.py` compares the tables with the pinned Chromium
checkout. Run it after every Chromium update and classify what it lists.

- **Set**: Zitter sets it for the default partition of a regular profile.
- **Default**: the default is what Zitter wants, or the field doesn't apply.
- **Open**: Chrome sets it and Zitter should decide. See `backlog.md`.

## NetworkContextFilePaths

| Field | State | Note |
| --- | --- | --- |
| `shared_dictionary_directory` | Set | macOS only; Windows keeps dictionaries in memory |
| `http_cache_directory` | Set | `Network/Cache` on macOS, `Cache` on Windows |
| `no_vary_search_directory` | Default | The service puts it beside the cache |
| `logical_invalidation_directory` | Default | The service puts it beside the cache |
| `data_directory` | Set | `Network` |
| `unsandboxed_data_path` | Set | Windows only |
| `cookie_database_name` | Set | `Cookies` |
| `device_bound_sessions_database_name` | Open | In memory |
| `trust_token_database_name` | Default | Private State Tokens stay in memory |
| `http_server_properties_file_name` | Set | `Network Persistent State` |
| `transport_security_persister_file_name` | Set | `TransportSecurity` |
| `reporting_and_nel_store_database_name` | Default | Reports to sites stay in memory |
| `sct_auditing_pending_reports_file_name` | Default | Auditing is off |
| `trigger_migration` | Set | Windows only |

## NetworkContextParams

| Field | State | Note |
| --- | --- | --- |
| `user_agent` | Default | Content fills it from the browser client |
| `accept_language` | Set | `ApplyBrowsingNetworkPreferences` |
| `enable_brotli` | Default | On |
| `enable_zstd` | Set | On |
| `enable_referrers` | Default | The profile's setting acts in the renderer |
| `validate_referrer_policy_on_initial_request` | Default | On |
| `proxy_resolver_factory` | Default | Without it macOS and Windows run PAC scripts themselves |
| `system_proxy_resolver` | Default | Chrome uses it behind a switch |
| `dhcp_wpad_url_client` | Default | ChromeOS only |
| `enable_encrypted_cookies` | Default | On |
| `restore_old_session_cookies` | Set | On: Zitter always reopens the last session |
| `persist_session_cookies` | Set | As above |
| `http_cache_enabled` | Default | On |
| `http_cache_max_size` | Default | Chosen from free disk space |
| `http_cache_file_operations_factory` | Default | Content fills it when the platform needs it |
| `encryption_provider` | Default | Enterprise cache encryption |
| `check_clear_text_permitted` | Default | Android only |
| `initial_ssl_config` | Open | Chrome's TLS settings and policies |
| `ssl_config_client_receiver` | Open | As above |
| `initial_proxy_config` | Default | Content follows the system proxy |
| `proxy_config_client_receiver` | Default | As above |
| `initial_custom_proxy_config` | Default | Not used |
| `custom_proxy_config_client_receiver` | Default | Not used |
| `custom_proxy_connection_observer_remote` | Default | Not used |
| `proxy_config_poller_client` | Default | Not used |
| `proxy_error_client` | Default | Extension `proxy` API, not supported |
| `socket_brokers` | Default | Not used |
| `pac_quick_check_enabled` | Default | On |
| `enable_certificate_reporting` | Default | Off |
| `enforce_chrome_ct_policy` | Open | Needs a fresh CT log list first (S4) |
| `sct_auditing_mode` | Default | Off; it reports to Google |
| `ct_policy` | Open | With `enforce_chrome_ct_policy` |
| `cert_verifier_params` | Default | Content creates them |
| `cookie_manager_params` | Set | Third-party blocking goes through the cookie manager |
| `cookie_manager` | Default | Content connects it |
| `cookie_store_ready_callback` | Default | Not used |
| `enable_domain_reliability` | Default | Off; it reports to Google |
| `domain_reliability_upload_reporter` | Default | As above |
| `discard_domain_reliablity_uploads` | Default | As above |
| `reporting_delivery_interval` | Default | Tests only |
| `skip_reporting_send_permission_check` | Default | Tests only |
| `cors_origin_access_list` | Default | Content fills it for extensions |
| `cors_exempt_header_list` | Default | No Chrome headers are sent |
| `hsts_policy_bypass_list` | Default | Enterprise policy |
| `http_auth_static_network_context_params` | Default | |
| `reset_http_cache_backend` | Default | |
| `split_auth_cache_by_network_anonymization_key` | Open | HTTP sign-ins are shared between top-level sites |
| `require_network_anonymization_key` | Default | Debugging aid |
| `win_permissions_set` | Default | Content sets it |
| `file_paths` | Set | See above |
| `block_trust_tokens` | Default | |
| `shared_dictionary_enabled` | Default | Content turns it on |
| `shared_dictionary_cache_max_size` | Default | |
| `acam_preflight_spec_conformant` | Default | On |
| `cookie_encryption_provider` | Set | Keychain on macOS, DPAPI on Windows |
| `device_bound_sessions_enabled` | Open | Sessions tied to the device |
| `device_bound_sessions_restricted_sites` | Default | |
| `device_bound_sessions_network_observer` | Default | Goes with device-bound sessions |
| `bound_sessions_unexportable_key_service` | Default | Goes with device-bound sessions |
| `stale_dns_enabled` | Default | |
| `quic_idle_connection_timeout_seconds` | Default | |
| `enable_encrypted_http_cache` | Default | Enterprise cache encryption |
| `initial_variations_headers` | Default | No field trials are fetched |
| `use_platform_ech_policy` | Default | Android only |
