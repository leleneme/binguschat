// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models.Responses;

/// <summary>Public Ed25519 JWK. No private key fields are represented.</summary>
public sealed record SigningKeyResponse(string Kid, string Kty, string Crv, string Alg, string Use, string X);
