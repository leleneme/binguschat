// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Binguschat.Id.Web;
using Microsoft.AspNetCore.Mvc.RazorPages;

namespace Binguschat.Id.Pages;

public sealed class PrivacyModel(AppConfig config) : PageModel
{
    public PrivacyOptions Details => config.Privacy;
    public RetentionOptions Retention => config.Retention;

    public string Describe(string value) => string.IsNullOrWhiteSpace(value)
        ? UiMessages.Get("privacy.not_provided")
        : value;
}
