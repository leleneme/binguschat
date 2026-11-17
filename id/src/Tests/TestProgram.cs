// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Xunit;
using Xunit.Runner.InProc.SystemConsole;

[assembly: Xunit.v3.Parallelization(Mode = Xunit.Sdk.ParallelMode.None)]

namespace Binguschat.Id.Tests;

public static class TestProgram
{
    internal static TestApplication App { get; private set; } = null!;

    public static async Task<int> Main(string[] args)
    {
        await using var app = await TestApplication.StartAsync();
        App = app;

        using var runner = new ConsoleRunner(args);
        return await runner.EntryPoint();
    }
}
