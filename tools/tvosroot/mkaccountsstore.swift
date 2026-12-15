// mkaccountsstore.swift: the CoreData store `accountsd` expects, built on the host from the guest's
// own model.
//
// `accountsd` adds one persistent store and asserts `Unexpected number of persistent stores (0),
// expected 1` when the add returns nil, on the queue `NSManagedObjectContext`, which ends the daemon
// fifteen milliseconds after launchd starts it (docs/limits.md, L27).  A store it accepts has to be
// a SQLite store of the model shipped in its own bundle, so this program loads that model —
// `AccountsDaemon.framework/accounts.momd`, current version `accounts29` — and lets CoreData create
// the schema, exactly as the daemon would if the file were absent and writable.
//
//   swift tools/tvosroot/mkaccountsstore.swift <model.momd> <out/Accounts3.sqlite>
//
// The file it leaves behind is the seed of `scripts/mktvosroot-display.sh`, which sets its mode to
// 666: the guest is not the owner of what a plain user writes into the image, so the daemon can
// write it only if everybody can.  Nothing of Apple's is redistributed — the store is generated
// here, from a model of the reader's own IPSW, on the reader's own disk.

import CoreData
import Foundation

func fail(_ what: String) -> Never {
    FileHandle.standardError.write(Data("mkaccountsstore: \(what)\n".utf8))
    exit(1)
}

guard CommandLine.arguments.count == 3 else {
    fail("usage: mkaccountsstore MODEL.momd OUT.sqlite")
}

let modelURL = URL(fileURLWithPath: CommandLine.arguments[1])
let outURL = URL(fileURLWithPath: CommandLine.arguments[2])

guard let model = NSManagedObjectModel(contentsOf: modelURL) else {
    fail("no model at \(modelURL.path)")
}
guard model.entities.count > 0 else {
    fail("the model at \(modelURL.path) has no entity")
}

try? FileManager.default.removeItem(at: outURL)
let coordinator = NSPersistentStoreCoordinator(managedObjectModel: model)
do {
    _ = try coordinator.addPersistentStore(
        ofType: NSSQLiteStoreType, configurationName: nil, at: outURL,
        options: [NSMigratePersistentStoresAutomaticallyOption: true,
                  NSInferMappingModelAutomaticallyOption: true])
} catch {
    fail("\(outURL.path): \(error)")
}

let identifiers = model.versionIdentifiers.map { "\($0)" }.sorted().joined(separator: ", ")
print("mkaccountsstore: \(outURL.path): \(model.entities.count) entities, version \(identifiers)")
for entity in model.entities.sorted(by: { ($0.name ?? "") < ($1.name ?? "") }) {
    print("mkaccountsstore:   \(entity.name ?? "?"): \(entity.properties.count) properties")
}
