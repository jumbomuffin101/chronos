# Executable milestone plans

The roadmap is the ordered plan. Keep one active execution block in docs/autonomous-progress.md. Expand complex work into .agent/<milestone>.md and link it from the block. A new session must be able to resume from disk alone.

1. Record goal, exclusions, dependency decisions, base SHA, staged/unstaged/untracked inventory, backup location and relevant source paths. Reconcile drift before continuing.
2. List small ordered checkboxes with a concrete edit, test command, expected observable result and safe retry or rollback for each. Start fixes with a reproducer. Use disposable copies for destructive scenarios.
3. After each checkpoint record date, source identity including dirty state, environment, command, actual counts, artifacts, failures and remaining uncertainty. Distinguish inherited evidence. Log plan changes with reasons and retain superseded decisions.
4. Compare outcomes with the roadmap gate and definition of done. Update user and technical docs. Mark PASS only with evidence, BLOCKED with a specific unblock step, or REVIEW for unresolved safety acceptance. Record reviewer and scope when approved. A technical pass never authorizes merge.
5. Archive the decision in the ledger, name the next runnable command and expected outcome, and advance only when dependencies permit. Recheck the diff and backup before ending. Never erase a failed attempt when a retry passes.
