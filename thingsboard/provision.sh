#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Set up ThingsBoard for the gateway through its REST API, from the exports
# in this folder. Safe to run again: what exists is updated, not duplicated.
#
#   thingsboard/provision.sh
#
#   1. device profile  "Thermal gateway"   from device-profile.json
#   2. alarm rule      "Thermal hotspot"   from alarm-rule.json, on that profile
#   3. customer        "Demo Plant"
#   4. device          thermal-gw-01, with that profile, assigned to Demo Plant
#   5. dashboard       "Thermal Gateway"   from dashboard.json, assigned to Demo Plant
#   6. access token    into service/config/gateway.local.conf, if that file
#                      does not exist yet
#
# Environment (defaults in brackets):
#   TB_URL       ThingsBoard base URL [http://localhost:8080]
#   TB_USER      tenant administrator [tenant@thingsboard.org]
#   TB_PASS      its password         [tenant]
#   TB_DEVICE    device name          [thermal-gw-01]
#   TB_CUSTOMER  customer title       [Demo Plant]
#
# Needs curl and jq. The JWT and the access token are never printed or put on
# a command line.

set -euo pipefail

TB_URL="${TB_URL:-http://localhost:8080}"
TB_USER="${TB_USER:-tenant@thingsboard.org}"
TB_PASS="${TB_PASS:-tenant}"
TB_DEVICE="${TB_DEVICE:-thermal-gw-01}"
TB_CUSTOMER="${TB_CUSTOMER:-Demo Plant}"

here="$(cd "$(dirname "$0")" && pwd)"
local_conf="$(cd "$here/.." && pwd)/service/config/gateway.local.conf"

die() {
	echo "provision: $*" >&2
	exit 1
}
say() { echo "provision: $*"; }

command -v curl >/dev/null || die "curl not found"
command -v jq >/dev/null || die "jq not found"
for f in device-profile.json alarm-rule.json dashboard.json; do
	[[ -r "$here/$f" ]] || die "missing $here/$f"
done

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# api <method> <path> [json-body]: prints the reply body, fails on HTTP errors.
api() {
	local method="$1" path="$2" status
	local args=(-sS -o "$tmp/body" -w '%{http_code}' --max-time 30 -X "$method"
		-H 'Content-Type: application/json')
	[[ -f "$tmp/auth" ]] && args+=(-H @"$tmp/auth")
	if [[ $# -ge 3 ]]; then
		status="$(curl "${args[@]}" --data-binary @- "$TB_URL$path" <<<"$3" || true)"
	else
		status="$(curl "${args[@]}" "$TB_URL$path" || true)"
	fi
	case "$status" in
	2??) cat "$tmp/body" ;;
	000) die "cannot reach ThingsBoard at $TB_URL (is it running?)" ;;
	*) die "$method $path: HTTP $status $(head -c 300 "$tmp/body")" ;;
	esac
}

# get_or_empty <path>: like api GET, but prints nothing for 404.
get_or_empty() {
	local status
	status="$(curl -sS -o "$tmp/body" -w '%{http_code}' --max-time 30 -H @"$tmp/auth" "$TB_URL$1" || true)"
	case "$status" in
	200) cat "$tmp/body" ;;
	404) ;;
	000) die "cannot reach ThingsBoard at $TB_URL (is it running?)" ;;
	*) die "GET $1: HTTP $status $(head -c 300 "$tmp/body")" ;;
	esac
}

urlenc() { jq -rn --arg s "$1" '$s|@uri'; }

# Keep id, version and createdTime of an existing entity, take the rest from
# the export. version is needed for ThingsBoard's optimistic locking.
merge='if $old == null then . else . + ($old | {id, version, createdTime}) end'

# --- Log in as the tenant administrator ---------------------------------------
login="$(jq -n --arg u "$TB_USER" --arg p "$TB_PASS" '{username: $u, password: $p}')"
token="$(api POST /api/auth/login "$login" | jq -r '.token // empty')" ||
	die "login failed for $TB_USER: set TB_USER and TB_PASS"
[[ -n "$token" ]] || die "login reply has no token"
printf 'X-Authorization: Bearer %s\n' "$token" >"$tmp/auth"
unset token

# --- 1. Device profile ---------------------------------------------------------
name="$(jq -r .name "$here/device-profile.json")"
old="$(api GET "/api/deviceProfiles?pageSize=100&page=0&textSearch=$(urlenc "$name")" |
	jq --arg n "$name" '[.data[] | select(.name == $n)][0]')"
profile_id="$(jq --argjson old "$old" "$merge" "$here/device-profile.json" |
	{ body="$(cat)"; api POST /api/deviceProfile "$body"; } | jq -r .id.id)"
say "device profile '$name' $([[ "$old" == null ]] && echo created || echo updated)"

# --- 2. Alarm rule on the profile ----------------------------------------------
name="$(jq -r .name "$here/alarm-rule.json")"
old="$(api GET "/api/alarm/rules/DEVICE_PROFILE/$profile_id?pageSize=100&page=0" |
	jq --arg n "$name" '[.data[] | select(.name == $n)][0]')"
body="$(jq --argjson old "$old" --arg p "$profile_id" \
	"$merge | .entityId = {entityType: \"DEVICE_PROFILE\", id: \$p}" "$here/alarm-rule.json")"
api POST /api/alarm/rule "$body" >/dev/null
say "alarm rule '$name' $([[ "$old" == null ]] && echo created || echo updated)"

# --- 3. Customer ----------------------------------------------------------------
customer_id="$(get_or_empty "/api/tenant/customers?customerTitle=$(urlenc "$TB_CUSTOMER")" | jq -r '.id.id // empty')"
if [[ -z "$customer_id" ]]; then
	customer_id="$(api POST /api/customer "$(jq -n --arg t "$TB_CUSTOMER" '{title: $t}')" | jq -r .id.id)"
	say "customer '$TB_CUSTOMER' created"
else
	say "customer '$TB_CUSTOMER' exists"
fi

# --- 4. Device ------------------------------------------------------------------
device="$(get_or_empty "/api/tenant/devices?deviceName=$(urlenc "$TB_DEVICE")")"
if [[ -z "$device" ]]; then
	device="$(jq -n --arg n "$TB_DEVICE" --arg p "$profile_id" \
		'{name: $n, deviceProfileId: {entityType: "DEVICE_PROFILE", id: $p}}')"
	say "device '$TB_DEVICE' created"
else
	device="$(jq --arg p "$profile_id" '.deviceProfileId = {entityType: "DEVICE_PROFILE", id: $p}' <<<"$device")"
	say "device '$TB_DEVICE' exists, profile set"
fi
device_id="$(api POST /api/device "$device" | jq -r .id.id)"
api POST "/api/customer/$customer_id/device/$device_id" >/dev/null
say "device '$TB_DEVICE' assigned to '$TB_CUSTOMER'"

# --- 5. Dashboard ---------------------------------------------------------------
title="$(jq -r .title "$here/dashboard.json")"
old="$(api GET "/api/tenant/dashboards?pageSize=100&page=0&textSearch=$(urlenc "$title")" |
	jq --arg t "$title" '[.data[] | select(.title == $t)][0]')"
dashboard_id="$(jq --argjson old "$old" "$merge" "$here/dashboard.json" |
	{ body="$(cat)"; api POST /api/dashboard "$body"; } | jq -r .id.id)"
say "dashboard '$title' $([[ "$old" == null ]] && echo created || echo updated)"
api POST "/api/customer/$customer_id/dashboard/$dashboard_id" >/dev/null
say "dashboard '$title' assigned to '$TB_CUSTOMER'"

# --- 6. Access token for the service ---------------------------------------------
if [[ -e "$local_conf" ]]; then
	say "$local_conf exists, not changed"
	say "  it needs: [mqtt] token = <access token of $TB_DEVICE>"
else
	(
		umask 077
		api GET "/api/device/$device_id/credentials" |
			jq -r '"# Written by thingsboard/provision.sh. Ignored by git.\n[mqtt]\ntoken = \(.credentialsId)"' \
				>"$local_conf"
	)
	say "access token written to $local_conf"
fi

say "dashboard: $TB_URL/dashboards/$dashboard_id"
