# Nuvio Noir 0.4.0 local commits

Changes on the release branch relative to main at `dd18b2c3`. Each helper commit is included in its original history.

| SHA | Work |
| --- | --- |
| `190eecc86513fe4a101ed1cbffb200cc867a2012` | Review the C6 session and define the 0.4.0 interaction and performance targets |
| `23538f63bb4922bf99e9f4797d4e344ce84cc668` | Measure idle TV swaps without software throttling, recheck 50 Hz and cap the webOS picture cache |
| `1ffb516a0ba639c8ef8230c628211024fdb5ec0a` | Use the active audio report for both the Atmos badge and the player chip |
| `8735b140b34adc114a4099807e05d44ac90af830` | Share compact release labels with the player and reserve safe space for Streams actions |
| `273bba1eb2a5efcc306ad218fc90e8843c619d43` | Carry focus velocity through remote repeats and simplify artwork transitions |
| `814e500282a67c8e9384b17096d0d93e8f1cd375` | **Helper** · Enforce debrid-only playback and overlap source lookup |
| `dac1f50cfa026119148917fbb3bd3a5d9bb02e86` | Integrate debrid-only playback checks and overlap capability discovery |
| `6820d499ca7edfe0f2a0e4137673047e6c775bf6` | Keep torrents out of debrid-only lists before applying the row cap |
| `ccdd743e92a4cb975aa6472dbc04cbc3c2f1a89e` | **Helper** · Recover addon reads and coalesce TMDB requests |
| `d8fcc6420089763196b063cedfcd987932f0cacc` | Integrate bounded addon recovery and TMDB request reuse |
| `f448678b3f51142872560052d8ad78f332ce1e2d` | Apply transport recovery to stream lookups and reuse warm lists in Sources |
| `9d4b961f8a760c9f31a864bb39c41bdc4a0ccb30` | **Helper** · Parse complete addon labels and rank cached Dolby sources |
| `d2746cce2845d05af7451644e3df26c0b4e65876` | **Helper** · Deduplicate releases in combined source lists |
| `4da8b07d84ab6a72f450eaaf16048444e2cb4a07` | Give catalogue Home a hero, carry title art into detail and strengthen card focus |
| `036c21a25cc5c8c828be0288cb8a8e144d78398f` | Integrate cross-addon deduplication and route-aware badges in both source lists |
| `fc2a83a0d8bc7e3b8ceed1a9acc05faa47a3e778` | Keep unverified Dolby labels on the recommendation with explicit uncertainty |
| `646b3f30445536f2c92e77ae756f35f9fd13a933` | Recover Home focus when a leading feed is empty and ease late cast into detail |
| `5ff595192f6a7f13ed1280ff22648524d7417552` | Separate transport status from trays and increase picker contrast over video |
| `99f249099de52def97b40be4556c65785ecd840b` | Lift focused profiles over an opaque backdrop and spring between settings sections |
| `8253a3166e0dd4584c7c5151092051626e2fee32` | Bound text formatting and clear host and webOS compiler diagnostics |
| `fac1b4d93af6539ee64195a57762ad52e687df5b` | Shape display titles and steady clocks in Onest, scaling shared text without rerasterising |
| `70412a890464d445ad184bb3c809f4ac1d42de5a` | Distinguish file claims, simplify release headings and update Debrid only translations |
| `21ad52d05532a53aa24b91777f221142fcedce0c` | Measure source selection and first picture intervals without logging media identifiers |
| `7d774a8907b26a36f441aa540e3642c41893822e` | Draft the 0.4.0 release notes and six in-app highlights |
| `a6baaae2cf305f2bd146d6ff08416c524a2c199b` | Capture eight native before-and-after pairs and the audio and subtitle trays offline |
| `21a41535e7389913bee930d8f8d1928f062e159e` | Merge the main branch with the cinematic splash and artwork API |
| `a6322a356e218a1f2add103db6b04ff4be6b057d` | Merge the technical scan from main |
| `78ee720059ad5c61aaa7cd4532cd722b43c633c1` | Use bundled art for sign-in, missing backdrops and empty shelf, search and offline states |
| `bcf1e321f9f922d9c5fc2e8d051ab326269a28d8` | Move skip lookups to TheIntroDB v4 and validate episode, cut and warm generation |
| `2b5ac9d98544a80d063177877b000fc3b27ad481` | Merge the final four artwork files from main |
| `0aa8d2b68aebfaaee6f13f206d727b5dfd92df63` | Keep eight explicit searches per profile with remove, clear and opt-out controls |
| `d3f3d6b335d9a6002ff45424df523d9c846d25cf` | Count TMDB wire requests by endpoint and report shared reads without identifiers |
| `ad495bd55abd233a135b4e5e50f0574b4222bc4f` | Resolve recommendation IDs near focus and surface ratings, gems and history shelves |
| `b28b04675988019f882fba8bf3a3fcf36b0d0df3` | **Helper** · Measure presentation cadence and budget artwork under pressure |
| `3cbf27bff252a8ae07e205d0cd814cfeecfaceee` | **Helper** · Share stream prefetch with playback and prefer structured release evidence |
| `888b449f633c7cdf4ec97a80c69f5b893e46951f` | Compare stock and candidate ACG manifests through offline IPK and feed roundtrips |
| `02be10f7ca59e6af677b45816397769e0a6d2bdc` | Integrate presentation telemetry and pressure-aware artwork limits |
| `399816bd352defd745119c12c52808bf590fb62d` | **Helper** · Add native TMDB Discover and catalog grid filters |
| `ba765459a5f76768377feaa796279aa62547d801` | Integrate native Discover, manifest filters and stable loaded-title sorting |
| `b3b044c1a7b8b87a31dc84ceac9354a607357570` | Integrate shared in-flight stream lookups and structured track evidence |
| `6c82033bf9d9bd4e11eacc446a8a7074c506bc14` | Open Discover from the TV bar and give catalog filters, ratings and artwork a focused layout |
| `90903f7461816842ad2f5fa473de40eab2dd98a8` | Exercise Discover, catalog filtering, login and empty artwork with isolated Mac fixtures |
| `f0dc3a528cf25535d03b75c1708bdf7a8332bc5c` | Keep applied Discover filters per profile, add pointer access and credit TMDB in About |
| `e7a199cbdfdd4640ab72380b2ca6f65c55f10e8c` | Leave unopened provider tabs cold on webOS to protect the foreground request lane |
| `6b705ed2056f9c65370ba53702b49547896b3380` | Round out the release draft with Discover, search, in-flight listings and v4 skip markers |
| `d6a0ab98f8c3622467202b5f97f89af707e38779` | Require a stable majority of idle swaps and revisit slow calibration after video |
| `43b4b0883049daebd5e7be018ed4ac9dd4c6fde2` | Publish 19 offline Mac views, discovery controls and reproducible C6 acceptance checks |
