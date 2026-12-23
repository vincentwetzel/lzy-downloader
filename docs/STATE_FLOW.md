# Download State Flow

This page maps one download item's lifecycle for contributors. It summarizes
the behavior specified in [`SPEC.md`](SPEC.md); the specification remains the
normative source when details change. The labels below are conceptual states,
not a persisted C++ enum. UI and API status text can include more detailed
worker progress.

## Item lifecycle

```mermaid
flowchart TD
    A[Request accepted] --> B{Media type}
    B -->|Video or audio| C[Playlist check]
    B -->|Gallery| D[Queued]
    C -->|Single item or transient ordinary URL fallback| D
    C -->|Expanded playlist/search| E[Queue selected entries]
    E --> D
    C -->|Explicit playlist error or missing yt-dlp| F[Failed]
    C -->|User cancels selection| X[Request ends]

    D --> G[Active worker]
    G -->|Progress stages| G
    G -->|Pause| H[Paused]
    H -->|Resume| D
    G -->|Stop| I[Stopped]
    G -->|Eligible extractor error; one pivot| D
    G -->|Other worker error or pivot already used| F
    G -->|Worker succeeds| J[Finalizing]

    J -->|Verified and moved to destination| K[Completed]
    J -->|Verification, processing, or destination error| F

    I -->|Resume or retry| D
    F -->|Retry| D
    H -->|Clear| X
    I -->|Clear; optional temporary cleanup| X
    F -->|Clear; optional temporary cleanup| X
    K -->|Clear history/queue row| X
```

The labels are conceptual, not a persisted C++ enum; detailed worker stages
appear as progress text within the active state. See [`SPEC.md`](SPEC.md) for
the authoritative queue, recovery, probing, and finalization contracts, and
[`ARCHITECTURE.md`](ARCHITECTURE.md) for component responsibilities.
