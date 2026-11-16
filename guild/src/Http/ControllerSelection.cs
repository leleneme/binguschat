// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Reflection;
using Binguschat.Guild.Controllers;
using Microsoft.AspNetCore.Mvc.ApplicationParts;
using Microsoft.AspNetCore.Mvc.Controllers;

namespace Binguschat.Guild.Http;

/// <summary>Keep privileged controllers out of the public application's route table.</summary>
public sealed class ControllerSelection(bool administration) : IApplicationFeatureProvider<ControllerFeature>
{
    public void PopulateFeature(IEnumerable<ApplicationPart> parts, ControllerFeature feature)
    {
        foreach (var controller in feature.Controllers.ToArray())
        {
            if ((controller.AsType() == typeof(AdminController)) != administration)
            {
                feature.Controllers.Remove(controller);
            }
        }
    }
}
