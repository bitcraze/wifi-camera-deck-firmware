# Camera Deck protocol

The Camera Deck protocol is layered so transport-independent Link semantics,
the UART transport binding, and application control semantics remain separate.
This directory is the Camera Deck product entry point. Reusable protocol
building blocks live in [`common/`](common/).

## Layers

```text
UART bytes
  -> UART binding and packet envelope
       -> Common Link
            service 0: Link Management Service
            opaque session handles from the pull-based Service Catalog:
              -> bitcraze.control
              -> bitcraze.console
              -> future routed/bulk service contracts
```

## Documents

- [Camera Deck UART profile](uart-profile.md): Camera Deck role assignment,
  required services, startup liveness, and product/runtime recovery policy.
- [Common Link protocol](common/link.md): transport-independent roles, session
  lifecycle, Link Management, catalog and opaque handles, fault handling, MTU,
  and software backpressure.
- [UART binding](common/uart-binding.md): UART preconditions, byte envelope,
  packet encoding, CRC, parsing, and resynchronization.
- [Control Service](common/control-service.md): reusable machine-readable
  configuration, status, commands, metadata, and schema module contract.
- [Console Service](common/console-service.md): reusable human-readable
  development console/log stream contract.

Future Camera Deck-specific schema modules and routed services, such as CPX,
CRTP, or another protocol over the Common Link, should get their own documents
at this level unless they are reusable across products.

## Design principles

- The Common Link defines sessions, opaque handles, payload units, MTU, and credit without depending on UART packet details.
- The UART binding is a thin envelope: it delimits packets, carries Link units, and detects corruption.
- Link Management owns Bootstrap establishment, point-to-point link safety, boot notices, pull-based Service Discovery, and frame-slot credit.
- Link Establishment makes the link Active before Service Discovery; descriptor queries never activate services.
- The Target owns an immutable Service Catalog. Normal-service handles are opaque local values, not globally assigned service identities.
- The Control Service owns the Control Data Model and can use a path/value design without affecting the lower link design.
- Console output is not machine-readable Control Data Model state and travels through a separate Console Service.
- Services own their own payload semantics, including any chunking or reassembly above the negotiated frame payload size.

See [ADR 0001](../adr/0001-layered-uart-control-link.md) for the architecture decision behind this split.
See [ADR 0002](../adr/0002-link-local-service-table.md) for the service discovery identity decision.
