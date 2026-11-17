// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Jose;
using NSec.Cryptography;

namespace Binguschat.Guild.Services.Core;

/// <summary>Connects jose-jwt's verification extension to NSec; JWS parsing stays in jose-jwt.</summary>
internal sealed class Ed25519Algorithm : IJwsAlgorithm
{
    public byte[] Sign(byte[] securedInput, object key) =>
        throw new NotSupportedException("Guilds verify admission proofs; they never sign them");

    public bool Verify(byte[] signature, byte[] securedInput, object key) =>
        SignatureAlgorithm.Ed25519.Verify((PublicKey)key, securedInput, signature);
}
