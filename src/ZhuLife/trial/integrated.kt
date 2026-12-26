    private val nineQueue = java.util.ArrayDeque<ImeKeyAction>()
    private var nineEpoch = 0
    private var nineBusy = false
    private var nineActive = false
    private var nineRaw = ""
    private var ninePreview = ""
    private var ninePrefix = ""
    private var nineWords = emptyList<String>()
    private var nineSegments = emptyList<String>()
    private var nineFresh = true
    private var ninePrepared = false
    private var nineWarm = false // Accessed only on Main.worker.

    private fun prepareNine() {
        val app = host.applicationContext
        co.heyin.trial.Main.worker.execute {
            if (!ninePrepared) {
                ninePrepared = runCatching { co.heyin.trial.Main.prepare(app) }.isSuccess
            }
            nineWarm = ninePrepared && co.heyin.trial.Main.step(0, app.filesDir.path, false)
                .firstOrNull() == '\n'.code.toByte()
            if (nineWarm) RimeAccount.applyIncoming(app)
        }
    }

    private fun resetNine() {
        nineEpoch++
        nineQueue.clear()
        nineBusy = false
        nineFresh = true
        nineActive = false
        nineRaw = ""
        ninePreview = ""
        ninePrefix = ""
        nineWords = emptyList()
        nineSegments = emptyList()
    }

    private fun drawNine() {
        keyboard.setLayout(layout, shiftState, "确定")
        keyboard.setComposition(ninePrefix + ninePreview, true)
        keyboard.setCompositionCursor(-1)
        keyboard.setCandidates(nineWords, groupKey = "$ninePrefix|$nineRaw")
        keyboard.setSegments(nineSegments.map { it to it })
    }

    private fun routeNine(action: ImeKeyAction): Boolean {
        if (action is ImeKeyAction.CandidateTouch || layout != ImeLayout.Chinese) return false
        if (nineBusy) {
            // Never replay a positional selection against a newer candidate list.
            if (action !is ImeKeyAction.Candidate && action !is ImeKeyAction.Segment)
                nineQueue.addLast(action)
            return true
        }
        if (!nineActive && action !is ImeKeyAction.T9Digit) return false
        when (action) {
            is ImeKeyAction.T9Digit -> {
                if (action.digit !in '2'..'9') return false
                runNine(action.digit - '0')
            }
            is ImeKeyAction.Segment -> {
                val i = nineSegments.indexOf(action.replacement)
                if (i >= 0) runNine(100 + i)
            }
            is ImeKeyAction.Candidate -> if (action.index in nineWords.indices) runNine(1000 + action.index)
            ImeKeyAction.ExpandCandidates -> {
                keyboard.showExpandedCandidates()
                runNine(20)
            }
            ImeKeyAction.HidePanel -> keyboard.hidePanel()
            ImeKeyAction.Hide -> return false
            ImeKeyAction.Backspace -> runNine(1)
            ImeKeyAction.Clear -> { resetNine(); render() }
            ImeKeyAction.Space -> if (nineWords.isNotEmpty()) runNine(1000)
            ImeKeyAction.Enter -> {
                if (host.currentInputConnection?.commitText(ninePrefix + nineRaw, 1) == true) {
                    resetNine()
                    render()
                }
            }
            is ImeKeyAction.Text, is ImeKeyAction.Switch -> {
                if (nineWords.isNotEmpty()) {
                    nineQueue.addFirst(action)
                    runNine(1000)
                } else Toast.makeText(host,"请先确定或清空拼音",Toast.LENGTH_SHORT).show()
            }
            else -> Unit
        }
        return true
    }

    private fun runNine(key: Int) {
        val connection = host.currentInputConnection ?: return
        val epoch = nineEpoch
        val fresh = nineFresh
        val expanded = keyboard.candidatesExpanded
        nineBusy = true
        co.heyin.trial.Main.worker.execute {
            val result = runCatching {
                if (!ninePrepared) {
                    co.heyin.trial.Main.prepare(host)
                    ninePrepared = true
                }
                fun step(code: Int): String {
                    val value = String(co.heyin.trial.Main.step(code, host.filesDir.path, expanded), Charsets.UTF_8)
                    check(!value.startsWith("!"))
                    return value
                }
                val warm = nineWarm
                nineWarm = false
                if (fresh && !warm) step(0)
                step(key).split('\n').also { check(it.size >= 5) }
            }
            postCandidateUpdate update@{
                if (epoch != nineEpoch) return@update
                if (connection !== host.currentInputConnection || result.isFailure) {
                    resetNine()
                    render()
                    if (result.isFailure) Toast.makeText(host,"九键加载失败，请重试",Toast.LENGTH_SHORT).show()
                    return@update
                }
                val fields = result.getOrThrow()
                nineBusy = false
                nineFresh = false
                if (fields[0].isNotEmpty()) {
                    val accepted = connection.commitText(fields[0], 1)
                    val learn = accepted && correctionLearningEnabled
                    co.heyin.trial.Main.worker.execute {
                        val result = co.heyin.trial.Main.step(if (learn) 23 else 22, host.filesDir.path, false)
                        if (learn) RimeOutbox.enqueue(host.applicationContext, String(result, Charsets.UTF_8))
                        RimeAccount.applyIncoming(host.applicationContext)
                    }
                    if (!accepted) {
                        nineQueue.clear()
                        Toast.makeText(host,"未能上屏，请重新输入",Toast.LENGTH_SHORT).show()
                    }
                }
                ninePrefix = fields[1]
                nineRaw = fields[2].substringBefore('\t')
                ninePreview = fields[2].substringAfter('\t')
                nineActive = nineRaw.isNotEmpty() || ninePrefix.isNotEmpty()
                nineSegments = fields[3].split(' ').filter { it.isNotEmpty() }
                nineWords = fields.subList(4, fields.lastIndex)
                render()
                while (!nineBusy && nineQueue.isNotEmpty()) handle(nineQueue.removeFirst())
            }
        }
    }
