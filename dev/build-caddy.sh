#!/usr/bin/env bash

if ! command -v xcaddy >/dev/null 2>&1; then
    echo "xcaddy not found in PATH, exiting"
    exit 1
fi

# Cloudflare and dynamic DNS for home server deploys
xcaddy build --with github.com/caddy-dns/cloudflare --with github.com/mholt/caddy-dynamicdns