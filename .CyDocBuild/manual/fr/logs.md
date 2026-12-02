---
id: logs
title: Logs et types personnalisés
description: Associer niveaux, catégories et données structurées à vos messages.
section: Guides
order: 3
sourceRevision: 1
parent: welcome
---

## Décrire vos données {#custom}

```cpp
CYI_TYPE_DEFINE(AssetError, "com.myapp.asset-error", 1, "application/json",
                R"({"type":"object","properties":{"asset":{"type":"string"}}})");

void ReportAssetError() {
    // Sérialisation appartenant à l'application, réalisée avant l'émission.
    const char details[] = R"({"asset":"textures/brick","code":404})";
    CYI_LOG_DATA(Warning, "Assets", "Optional texture unavailable", AssetError,
                 cyi::Bytes{details, sizeof(details) - 1});
    CYI_EVENT_DATA("Asset result", AssetError,
                   cyi::Bytes{details, sizeof(details) - 1});
}
```

L'identité stable et la version décrivent le type de données ; `encoding` et
`schema` sont libres. JSON, texte ou une représentation binaire propre au
programme sont possibles. La bibliothèque ne dépend d'aucun sérialiseur et ne
formate aucun objet utilisateur. Les zéros dans les données binaires sont conservés.
L'application définit la représentation portable de ses données ; ne pas
transmettre directement un objet C++ contenant des pointeurs ou du padding.

Les types sont découverts automatiquement par le collecteur, sans inscription
sur le chemin producteur. Deux définitions avec la même identité et version
doivent avoir les mêmes encodage et schéma ; un conflit produit une erreur de
collecte et une perte déclarée. Pour un log, le message lisible reste séparé des
données structurées. Niveaux : `Trace`, `Debug`, `Info`, `Warning`, `Error`.

Limites par événement : 1024 octets de données pour un événement personnalisé ;
pour un log, jusqu'à 256 octets de message et 768 octets de données personnalisées.
Un message trop long est tronqué à une frontière UTF-8 et marqué. Des données
binaires trop grandes sont **rejetées entières**, jamais tronquées silencieusement.
Le nom de thread accepte jusqu'à 1024 octets. Ces bornes rendent le coût de copie
borné et suppriment toute allocation au moment de l'émission.

Les objets `Site`, `EventType`, `GpuQueue` utilisés manuellement, ainsi que leurs
chaînes, doivent rester immuables et vivants jusqu'au retour de `Stop()`.
Les macros créent des descriptions statiques. Ne pas décharger un module contenant
ces descriptions avant d'avoir arrêté et vidé la session.
