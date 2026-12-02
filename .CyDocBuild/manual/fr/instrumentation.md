---
id: instrumentation
title: Portées et métriques
description: Mesurer les fonctions et suivre compteurs et valeurs.
section: Guides
order: 2
sourceRevision: 1
parent: welcome
---

## Placer les macros {#macros}

Pour les unités de compilation qui n'utilisent que les macros d'instrumentation
(sans `Session` ni `Snapshot`), inclure `<CyInsightLib/Macros.hpp>` afin
d'éviter d'embarquer `<string>` et `<vector>`. `<CyInsightLib/CyInsight.hpp>`
inclut automatiquement `Macros.hpp` et ajoute l'API de session.

```cpp
#include <CyInsightLib/CyInsight.hpp>

// Déclarations au niveau namespace, partageables dans un en-tête.
CYI_COUNTER_DEFINE(Jobs, "Jobs completed", "items");
CYI_VALUE_DEFINE(Memory, "Memory used", "bytes", UInt64);

void Update() {
    CYI_FUNCTION();
    { CYI_SCOPE("Physics"); /* calcul */ }
    CYI_COUNTER_ADD(Jobs, 1);
    CYI_VALUE_SET(Memory, std::uint64_t(1048576));
    CYI_EVENT("Simulation ready");
    CYI_LOG(Info, "Simulation", "Update completed");
}

// Dans l'application hôte, hors du code à mesurer :
cyi::Session session;
cyi::Config config;
config.file = "capture.cytrace"; // chemin UTF-8 ; vide = lecture en direct seule
std::string error;
if (session.Start(config, error)) {
    CYI_THREAD_NAME("GameThread");
    CYI_FRAME_BEGIN(0);
    Update();
    CYI_FRAME_END();
    // Dans la boucle d'éditeur, lire les dernières données déjà collectées.
    auto latest = session.Read();
    // latest.latest_scopes, frame_scopes, frames, values, dropped, error...
    session.Stop();
}
```

La durée RAII se ferme aussi sur `return` et pendant le déroulement d'une
exception. `CYI_FUNCTION()` doit être la première instruction pour couvrir le
corps entier. Les durées sont des temps écoulés inclusifs, pas du temps CPU actif.
Les portées doivent être lexicales, imbriquées et terminées sur leur thread de
création. Une portée traversant un changement de thread ou la suspension d'une
coroutine nécessite une intégration spécifique, hors de cette version.

Les noms de portée, catégorie et métrique sont constants. Le message d'un log et
le nom d'un thread peuvent être dynamiques : ils sont copiés immédiatement.
Les arguments sont évalués une seule fois lorsqu'ils sont utilisés. Ils doivent
être sans effet de bord, car ils ne sont plus évalués lorsque le suivi est coupé.
Placer les macros de portée dans un bloc C++ avec accolades.

`Int64`, `UInt64` et `Double` sont les types de valeurs. Les compteurs utilisent
des entiers signés de 64 bits ; `CYI_COUNTER_SET` remet une valeur absolue,
`CYI_COUNTER_ADD` enregistre une variation. L'accumulation entière utilise les
64 bits modulo 2^64, sans débordement signé indéfini. Une métrique entière exige
une expression entière. Les observations numériques sont ordonnées par temps et par un numéro global
en cas d'égalité d'horloge. Cet ordre est partagé par le fichier et la lecture
en direct, y compris pour les remises à zéro depuis un autre thread. Pour
exprimer un ordre applicatif entre opérations concurrentes, synchroniser les
producteurs comme pour les données du programme.
