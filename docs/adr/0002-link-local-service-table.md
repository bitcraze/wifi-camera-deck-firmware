# Use pull-based Service Catalog discovery

The Target owns an immutable Service Catalog for each Active link session.
Link Establishment selects only the Link Version and Link MTU; the Initiator
then pulls the Service Count and any Service Descriptors it needs for local
binding. Descriptor queries are read-only and never activate services. A
service is usable as soon as the link is Active, its handle is valid, and
Frame-Slot Credit permits the frame.

Descriptors bind unique nonzero local handles to versioned, variable-length
Service Contract IDs of at most 24 bytes. Catalog ordinals are stable within a
session but have no ordering meaning. Duplicate Contract IDs are allowed
because a contract describes payload semantics and multiple service instances
may implement the same contract.

This keeps product metadata out of Link Management, avoids a global numeric
registry, permits peer-local bindings based on discovered descriptors, and
removes Target-side discovery state. The firmware borrows a runtime-owned
immutable descriptor array and an
exactly matching caller-owned mutable state array, so credits and RX slots stay
per service without catalog copies or a protocol-wide service-count constant.

**Tradeoff**

Pull discovery costs more packets than a wholesale table reply: one count
request/reply plus one request/reply per descriptor the Initiator needs. In
return, establishment has fixed bootstrap size, large catalogs scale without a
single-reply ceiling, and Initiators can stop after a partial catalog. Once
each preceding acknowledged transaction completes, successive ordinal queries
may select any valid ordinal without Target cursor state. A four-service
catalog takes ten management packets for a complete scan instead of two packets
for a single-table transfer.

**Considered options**

- Wholesale catalog transfer in establishment: rejected because catalog size
  would bound bootstrap scalability and couple activation to enumeration.
- Global numeric service registry: rejected because it gives local handles
  cross-product meaning and requires centralized allocation.
- Stateful enumeration cursor: rejected because independent successive ordinal
  access would mutate Target state and complicate recovery.
- Per-service MTU in descriptors: rejected because payload capacity and
  compatibility belong to each Service Contract.
