-- Read-only defaults baked into the firmware image. Overlay values by dropping
-- a file into /runtime/config (later files win, key by key).
return {
  network = {
    ssid = "p2p-phone-net",
    hidden = true,
    psk = "change-me-in-factory",  -- placeholder; a key stored by scripts/provision-pair.sh (NVS) overrides it
    country = "",                  -- two letters, e.g. "IN" or "US"; empty: world-safe channels 1..11
    channel = 0,                   -- 2.4 GHz AP channel; 0: default for the country (6). Same on both units
    role = "auto",                 -- "auto", "leader" or "follower"
    scan_ms = 3000,
    backoff_ms = 2000,
    lost_ms = 5000,
    max_followers = 4,
    subnet_candidates = {},        -- empty: derived from the SSID
    avoid = { "192.168.0.0/24", "192.168.1.0/24" },
  },
}
