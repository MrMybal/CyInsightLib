---
id: gpu
title: Images et zones GPU
description: Associer le travail aux images et fournir des temps GPU calibrés.
section: Guides
order: 4
sourceRevision: 1
parent: welcome
---

## Images et calibration {#frames}

Un seul thread possède les marques d'image. Les identifiants doivent être
uniques et croissants dans une session ; `UINT64_MAX` est réservé à « sans image ».
Un nouveau `CYI_FRAME_BEGIN(id)` ferme implicitement l'image précédente.
`CYI_FRAME_END()` ferme la dernière explicitement.

Une portée appartient à l'image active à son entrée, même si elle termine plus
tard. Sa durée entière est conservée. Le résultat de cette image peut être révisé
tant qu'elle reste dans l'historique ; les résultats plus anciens restent dans
la trace mais comptent dans `history_misses` pour la lecture en direct.
Les images non closes restent identifiées comme telles. Une capture arrêtée
au milieu d'une portée n'invente pas sa durée : seules les portées terminées
pendant cette session sont publiées.

```cpp
// L'appelant fournit cette calibration avant la première émission sur la file.
const cyi::GpuQueue graphics{"Graphics", true, gpu_epoch_ns, cpu_epoch_ns};
CYI_GPU_ZONE("Lighting", graphics, original_frame_id, gpu_begin_ns, gpu_end_ns);
```

`cpu_epoch_ns` est un temps renvoyé par `cyi::NowNs()` correspondant à
`gpu_epoch_ns`. Les temps GPU sont déjà convertis en nanosecondes par l'appelant.
La conversion de fréquence, les requêtes graphiques et la précision de la
calibration lui appartiennent. Une calibration ne doit pas être modifiée en
place ; créer une nouvelle description de file si nécessaire.

Sans calibration, `cyi::GpuQueue graphics{"Graphics"};` conserve les temps GPU
bruts et les durées, avec le drapeau `UnalignedGpu`. CyInsight les montre dans
le journal et ne les superpose pas à une timeline CPU inventée. Les résultats
retardés conservent l'identifiant d'image fourni.
