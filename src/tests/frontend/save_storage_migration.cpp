// Licensed under GPLv3 or any later version.
// See LICENSE.txt.

#include <catch2/catch_test_macros.hpp>
#include <QTemporaryDir>
#include "citra_qt/configuration/save_storage_migration.h"

namespace {
namespace fs = std::filesystem;

struct MigrationFixture {
    QTemporaryDir temp;
    fs::path source = SaveStorage::NativePath(temp.path()) / "sdmc";
    fs::path destination = SaveStorage::NativePath(temp.path()) / "saves";
    fs::path identity = fs::path("Nintendo 3DS") / std::string(32, '0') / std::string(32, '1');
    fs::path title = identity / "title" / "00040000" / "00012345";
    fs::path save = title / "data";
    fs::path extdata = identity / "extdata" / "00000000" / "000123AB";

    MigrationFixture() {
        REQUIRE(temp.isValid());
        fs::create_directories(source);
        fs::create_directories(destination);
        Write(source / save / "00000001" / "main", "save");
        Write(source / save / "00000001.metadata", "metadata");
        Write(source / extdata / "user" / "save", "extdata");
        fs::create_directories(source / extdata / "boss");
        Write(source / extdata / "metadata", "extdata metadata");
        Write(source / extdata / "icon", "icon");
        Write(source / title / "content" / "00000000.app", "installed content");
    }

    static void Write(const fs::path& path, const QByteArray& data) {
        fs::create_directories(path.parent_path());
        QFile file(SaveStorage::DisplayPath(path));
        REQUIRE(file.open(QIODevice::WriteOnly));
        REQUIRE(file.write(data) == data.size());
        REQUIRE(file.flush());
    }

    bool Migrate(QString& error) const {
        return SaveStorage::MigrateSDArchives(SaveStorage::DisplayPath(source),
                                              SaveStorage::DisplayPath(destination), true, error);
    }
};
} // namespace

TEST_CASE("Native SD save migration copies only verified save archives", "[frontend][storage]") {
    MigrationFixture fixture;
    QString error;
    REQUIRE(fixture.Migrate(error));
    REQUIRE(SaveStorage::Fingerprint(fixture.source / fixture.save) ==
            SaveStorage::Fingerprint(fixture.destination / fixture.save));
    REQUIRE(SaveStorage::Fingerprint(fixture.source / fixture.extdata) ==
            SaveStorage::Fingerprint(fixture.destination / fixture.extdata));
    REQUIRE_FALSE(fs::exists(fixture.destination / fixture.title / "content"));
    REQUIRE(fs::exists(fixture.source / fixture.title / "content"));
    REQUIRE(fixture.Migrate(error));
}

TEST_CASE("Native SD save migration does not overwrite conflicts", "[frontend][storage]") {
    MigrationFixture fixture;
    const auto conflicting_save = fixture.destination / fixture.save / "00000001" / "main";
    MigrationFixture::Write(conflicting_save, "different");
    const auto before = SaveStorage::Fingerprint(fixture.destination / fixture.save);
    QString error;
    REQUIRE_FALSE(fixture.Migrate(error));
    REQUIRE_FALSE(error.isEmpty());
    REQUIRE_FALSE(fs::exists(fixture.destination / fixture.extdata));
    REQUIRE(before == SaveStorage::Fingerprint(fixture.destination / fixture.save));
}

TEST_CASE("Native SD save migration rejects nested and identical storage roots",
          "[frontend][storage]") {
    MigrationFixture fixture;
    QString error;
    const auto source = SaveStorage::DisplayPath(fixture.source);
    const auto nand = SaveStorage::DisplayPath(fixture.source.parent_path() / "nand");
    const auto nested = fixture.source / "save-storage";
    fs::create_directories(nested);
    REQUIRE_FALSE(SaveStorage::ValidateRoots(source, source, nand, error));
    REQUIRE_FALSE(SaveStorage::ValidateRoots(SaveStorage::DisplayPath(nested), source, nand,
                                             error));
    REQUIRE_FALSE(SaveStorage::MigrateSDArchives(source, SaveStorage::DisplayPath(nested), true,
                                                error));
}

TEST_CASE("Native SD save migration fails closed on missing previous source",
          "[frontend][storage]") {
    MigrationFixture fixture;
    QString error;
    const auto missing = SaveStorage::DisplayPath(fixture.source / "missing");
    const auto destination = SaveStorage::DisplayPath(fixture.destination);
    REQUIRE_FALSE(SaveStorage::MigrateSDArchives(missing, destination, true, error));
    REQUIRE(SaveStorage::MigrateSDArchives(missing, destination, false, error));
}

TEST_CASE("SD storage path comparisons need no filesystem canonicalization",
          "[frontend][storage]") {
    // These paths need not exist or even belong to a mounted drive.
    const auto root = QStringLiteral("X:/unmounted/SDMC");
    REQUIRE(SaveStorage::RootsOverlap(root, QStringLiteral("x:/unmounted/sdmc/./title")));
    REQUIRE(SaveStorage::RootsOverlap(root, QStringLiteral("X:/unmounted/temp/../SDMC/")));
    REQUIRE_FALSE(SaveStorage::RootsOverlap(root, QStringLiteral("X:/unmounted/sdmc-saves")));
    REQUIRE_FALSE(SaveStorage::RootsOverlap(root, QStringLiteral("Y:/unmounted/SDMC")));
}

TEST_CASE("Verified SD cleanup preserves installed content and redirected saves",
          "[frontend][storage]") {
    MigrationFixture fixture;
    QString error;
    REQUIRE(fixture.Migrate(error));
    const auto source = SaveStorage::DisplayPath(fixture.source);
    const auto destination = SaveStorage::DisplayPath(fixture.destination);
    std::vector<SaveStorage::VerifiedArchive> verified;
    REQUIRE(SaveStorage::VerifySDArchives(source, destination, true, verified, error));
    REQUIRE(verified.size() == 2);
    std::size_t removed = 0;
    REQUIRE(SaveStorage::DeleteVerifiedSDArchives(source, destination, verified, removed, error));
    REQUIRE(removed == 2);
    REQUIRE_FALSE(fs::exists(fixture.source / fixture.save));
    REQUIRE_FALSE(fs::exists(fixture.source / fixture.extdata));
    REQUIRE(fs::exists(fixture.source / fixture.title / "content" / "00000000.app"));
    for (const auto& archive : verified) {
        REQUIRE(SaveStorage::Fingerprint(fixture.destination / archive.relative) ==
                archive.manifest);
    }
}

TEST_CASE("Verified SD cleanup refuses changes before removing any archive",
          "[frontend][storage]") {
    MigrationFixture fixture;
    QString error;
    REQUIRE(fixture.Migrate(error));
    const auto source = SaveStorage::DisplayPath(fixture.source);
    const auto destination = SaveStorage::DisplayPath(fixture.destination);
    std::vector<SaveStorage::VerifiedArchive> verified;
    REQUIRE(SaveStorage::VerifySDArchives(source, destination, true, verified, error));
    MigrationFixture::Write(fixture.destination / fixture.extdata / "user" / "save", "changed");
    std::size_t removed = 0;
    REQUIRE_FALSE(SaveStorage::DeleteVerifiedSDArchives(source, destination, verified, removed,
                                                        error));
    REQUIRE(removed == 0);
    REQUIRE(fs::exists(fixture.source / fixture.save));
    REQUIRE(fs::exists(fixture.source / fixture.extdata));
    REQUIRE_FALSE(SaveStorage::VerifySDArchives(source, destination, true, verified, error));
    REQUIRE(verified.empty());
}
