// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models;

public sealed record Outcome<T>(T? Value, ServiceError? Error)
{
    public static Outcome<T> Success(T value) => new(value, null);

    public static Outcome<T> Fail(ServiceError error) => new(default, error);

    public override string ToString() => Error is null ? "Outcome[success]" : $"Outcome[{Error}]";
}
