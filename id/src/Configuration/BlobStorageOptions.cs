// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Id.Configuration;

public sealed class BlobStorageOptions : ConfigSection
{
    public string Provider { get; set; } = "filesystem";
    public FileSystemBlobStorageOptions Fs { get; set; } = new();
}

public sealed class BlobStorageValidator : AbstractValidator<BlobStorageOptions>
{
    public BlobStorageValidator()
    {
        RuleFor(storage => storage.Provider)
            .Equal("filesystem")
            .WithMessage("must be filesystem; no other providers are supported yet");

        RuleFor(storage => storage.Fs)
            .SetValidator(new FileSystemBlobStorageValidator());
    }
}

public sealed class FileSystemBlobStorageOptions : ConfigSection
{
    public string Root { get; set; } = "/var/lib/binguschat/blobs";
}

public sealed class FileSystemBlobStorageValidator : AbstractValidator<FileSystemBlobStorageOptions>
{
    public FileSystemBlobStorageValidator()
    {
        RuleFor(storage => storage.Root)
            .Cascade(CascadeMode.Stop)
            .NotEmpty()
            .Must(path => !path.Contains('\0'))
            .WithMessage("must be a valid directory path");
    }
}
