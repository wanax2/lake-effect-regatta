extends RefCounted
# The sailing school's lessons, in order. Rules are given in plain words after the Racing Rules of Sailing (2025-2028),
# simplified: the rule book has more detail and exceptions than a first course needs.
# scene: see school_diagram.gd. Headings: 315 = close-hauled on starboard tack, 45 = close-hauled on port tack, 180 = running.
const A: = "f2c94c"   # yellow boat
const B: = "5aa9e6"   # blue boat
const R: = "e5786d"   # red boat

const LIST: = [
	{"id": "race", "group": "Start here", "title": "How a race works",
	 "text": "A race starts on a line between the committee boat and a buoy, goes round marks in order, and ends on a finish line. The first mark is straight upwind, and no boat can sail straight into the wind: the closest is about 45 degrees to either side. So you zigzag up to it, which is called beating, and each turn through the wind is a tack. Coming back downwind you can point straight at the mark; turning with the wind behind you is a gybe.\n\nIn the game the panel at the top right always shows which leg you are on and how far the next mark is, and the chart (M) shows the course.",
	 "scene": {"wind": 0, "time": 8.0, "marks": [{"x": 50, "y": 8}, {"x": 36, "y": 52, "col": "e5484d"}, {"x": 64, "y": 52, "col": "f4f7f9"}],
		"lines": [{"a": [36, 52], "b": [64, 52]}], "notes": [{"x": 50, "y": 56, "text": "start line"}, {"x": 64, "y": 8, "text": "windward mark"}],
		"boats": [{"name": "", "col": A, "path": [[58, 55, 315], [43, 40, 315], [44, 37, 45], [58, 23, 45], [59, 20, 315], [50, 11, 315]]}]},
	 "quiz": [
		{"q": "Why does the boat zigzag on the way to the windward mark?", "options": ["To stay out of other boats' way", "Because a sailing boat cannot sail straight into the wind", "Because the rules require at least two tacks"], "answer": 1,
		 "why": "A sail only works at an angle to the wind, about 45 degrees at best. To get somewhere straight upwind you sail one way, tack, and sail the other."},
		{"q": "Turning the boat so the bow passes through the wind is called...", "options": ["A gybe", "A tack", "A luff"], "answer": 1,
		 "why": "Bow through the wind is a tack (you do it upwind). Stern through the wind is a gybe (you do it downwind). In the game both are on Space."}]},
	{"id": "tacks", "group": "Start here", "title": "Port tack and starboard tack",
	 "text": "Every right-of-way rule starts from one question: which tack is each boat on? Your tack is the side the wind comes over. Wind over the right-hand (starboard) side: you are on starboard tack. Wind over the left-hand (port) side: you are on port tack.\n\nThe easy way to tell is the boom. The sail always swings out to the side away from the wind, so boom out to the left means starboard tack, boom out to the right means port tack. In the game the TWA box at the top shows it too: a green S or a red P.",
	 "scene": {"wind": 0, "time": 5.0, "boats": [{"name": "A", "col": A, "tag": true, "path": [[40, 48, 315], [22, 30, 315]]}, {"name": "B", "col": B, "tag": true, "path": [[60, 48, 45], [78, 30, 45]]}]},
	 "quiz": [
		{"q": "The wind is coming over the left-hand side of your boat. Which tack are you on?", "options": ["Port tack", "Starboard tack"], "answer": 0,
		 "why": "The tack is named after the side the wind comes over. Left-hand side is port, so this is port tack - and your boom is out to the right."},
		{"q": "Which tack is the red boat on?", "options": ["Port tack", "Starboard tack"], "answer": 1,
		 "scene": {"wind": 0, "time": 4.0, "boats": [{"name": "", "col": R, "path": [[50, 12, 200], [44, 44, 200]]}]},
		 "why": "It is running downwind with its boom out to the left, so the wind is coming over its right-hand side: starboard tack. The boom tells you even when the wind is behind."}]},
	{"id": "start", "group": "Start here", "title": "The start",
	 "text": "Before the start a clock counts down, with flags and horns on the committee boat. You may sail anywhere while it runs, but at zero you must be behind the line. If any part of your boat is over the line at the gun you are 'OCS': you must go back, get completely behind the line, and start again, keeping out of the way of boats that started properly.\n\nA good start is simple to describe and hard to do: be right at the line, going full speed, as the clock reaches zero. Most beginners are late and slow. Hang about a few lengths below the line, then sheet in and go with 10 to 15 seconds left.",
	 "scene": {"wind": 0, "time": 6.0, "marks": [{"x": 26, "y": 28, "col": "e5484d"}, {"x": 74, "y": 28, "col": "f4f7f9"}], "lines": [{"a": [26, 28], "b": [74, 28]}], "notes": [{"x": 50, "y": 23, "text": "start line"}],
		"boats": [{"name": "", "col": A, "path": [[78, 50, 290], [62, 44, 300], [52, 36, 315], [42, 26, 315], [34, 18, 315]]}, {"name": "", "col": B, "path": [[52, 52, 315], [50, 50, 315], [44, 44, 315], [36, 36, 315], [28, 28, 315]]}]},
	 "quiz": [
		{"q": "Your bow crosses the line two seconds before the gun. What must you do?", "options": ["Nothing - two seconds is within the allowance", "Do a penalty turn", "Go back, get wholly behind the line, and start again"], "answer": 2,
		 "why": "There is no allowance. Over early means going back behind the line and restarting; the game tells you 'OCS' when it happens. A penalty turn does not fix it."}],
	 "drill": "start", "drill_note": "Now try it: seven boats, one start. The results tell you how many seconds after the gun you crossed and how fast you were going."},

	{"id": "rule10", "group": "The rules", "title": "Opposite tacks: port keeps clear",
	 "text": "Rule 10. When two boats are on opposite tacks, the boat on port tack must keep clear of the boat on starboard tack. This is the rule you will meet most: two boats beating upwind on converging zigzags.\n\nIf you are on port and a starboard boat is coming, you have two choices: bear away and pass behind its stern (a 'duck', as the blue boat does here), or tack before you get there. If you are on starboard you hold your course; sailors shout 'Starboard!' to make sure the other boat has seen them.",
	 "scene": {"wind": 0, "time": 6.0, "boats": [{"name": "A", "col": A, "tag": true, "path": [[74, 52, 315], [30, 8, 315]]}, {"name": "B", "col": B, "tag": true, "path": [[26, 50, 45], [40, 36, 45], [50, 36, 80], [60, 28, 45], [72, 16, 45]]}]},
	 "quiz": [
		{"q": "You are B, beating on port tack. A is on starboard and you will meet. Who keeps clear?", "options": ["A, because I am ahead", "Me (B): port tack keeps clear of starboard tack", "Whoever is going slower"], "answer": 1,
		 "scene": {"wind": 0, "time": 4.0, "boats": [{"name": "A", "col": A, "path": [[72, 48, 315], [54, 30, 315]]}, {"name": "B", "col": B, "path": [[30, 46, 45], [46, 30, 45]]}]},
		 "why": "Speed and who is ahead do not matter. On opposite tacks it is always the port-tack boat that keeps clear: duck behind A or tack."},
		{"q": "Both boats are running downwind. A's boom is out to the left, B's is out to the right. Who keeps clear?", "options": ["A", "B", "Neither - rule 10 is only for sailing upwind"], "answer": 1,
		 "scene": {"wind": 0, "time": 4.0, "boats": [{"name": "A", "col": A, "path": [[40, 10, 165], [46, 34, 165]]}, {"name": "B", "col": B, "path": [[62, 10, 195], [56, 34, 195]]}]},
		 "why": "Rule 10 works on every point of sailing. A's boom is to the left, so A is on starboard tack; B's is to the right, so B is on port and keeps clear."}]},
	{"id": "rule11", "group": "The rules", "title": "Same tack, side by side: windward keeps clear",
	 "text": "Rule 11. When two boats on the same tack overlap - neither is completely behind the other - the windward boat must keep clear of the leeward boat. Windward means the side the wind is coming from; the windward boat is the one nearer the wind.\n\nThe leeward boat may even turn up towards the wind (a 'luff') and the windward boat has to respond, as long as the leeward boat gives it room to do so. So think twice before you sail over the top of someone: you put yourself in the keep-clear seat.",
	 "scene": {"wind": 0, "time": 6.0, "notes": [{"x": 80, "y": 20, "text": "B is to windward"}],
		"boats": [{"name": "A", "col": A, "path": [[62, 54, 315], [48, 40, 315], [41, 28, 335], [37, 14, 335]]}, {"name": "B", "col": B, "path": [[70, 47, 315], [56, 33, 315], [50, 20, 340], [46, 5, 340]]}]},
	 "quiz": [
		{"q": "Both boats are on starboard tack and overlapped. Which one must keep clear?", "options": ["A, the boat further from the wind", "B, the boat nearer the wind", "The one that arrived second"], "answer": 1,
		 "scene": {"wind": 0, "time": 4.0, "boats": [{"name": "A", "col": A, "path": [[52, 46, 315], [38, 32, 315]]}, {"name": "B", "col": B, "path": [[60, 39, 315], [46, 25, 315]]}]},
		 "why": "B is nearer the wind, so B is the windward boat and keeps clear of A. It makes no difference who got there first."}]},
	{"id": "rule12", "group": "The rules", "title": "Same tack, one behind: the boat astern keeps clear",
	 "text": "Rule 12. When two boats are on the same tack and one is completely behind the other, the boat behind ('clear astern') keeps clear of the boat ahead. You may not sail into someone's stern, however much faster you are.\n\nTo pass you go round one side. Go to leeward and, once you overlap, you become the leeward boat with right of way under rule 11 - but you must give the other boat room at first, and you may not then luff it above your proper course. Go to windward and you are the keep-clear boat all the way past.",
	 "scene": {"wind": 0, "time": 6.0, "boats": [{"name": "A", "col": A, "path": [[54, 40, 315], [34, 20, 315]]}, {"name": "B", "col": B, "path": [[74, 58, 315], [58, 44, 310], [46, 38, 300], [32, 28, 315]]}]},
	 "quiz": [
		{"q": "You are catching a slower boat from directly behind, both on port tack. What are you allowed to do?", "options": ["Hold my course - the slower boat must move over", "Steer round it; I must not hit its stern", "Shout 'Starboard!' and carry on"], "answer": 1,
		 "why": "The boat clear astern keeps clear. Being faster gives you no rights; pick a side and go round."}]},
	{"id": "rule13", "group": "The rules", "title": "Tacking, and playing fair with right of way",
	 "text": "Rule 13. From the moment your bow passes through the wind until you are sailing close-hauled again, you must keep clear of every other boat. A tack is not a way to grab right of way at the last second: finish the tack with room to spare.\n\nTwo rules keep the right-of-way boat honest. Rule 15: when you gain right of way by your own action, you must at first give the other boat room to keep clear. Rule 16: when you have right of way and change course, you must give the other boat room to keep clear. Right of way is not a licence to trap someone.",
	 "scene": {"wind": 0, "time": 6.0, "boats": [{"name": "A", "col": A, "path": [[80, 52, 315], [44, 16, 315]]}, {"name": "B", "col": B, "tag": true, "path": [[30, 46, 45], [42, 34, 45], [46, 29, 0], [44, 25, 315], [34, 15, 315]]}]},
	 "quiz": [
		{"q": "You are on port and tack onto starboard right in front of a boat that is already on starboard. It has to swerve to miss you. Who broke a rule?", "options": ["The other boat: I was on starboard when we met", "I did: I had to keep clear until my tack was finished, with room for it to react", "Nobody: there was no contact"], "answer": 1,
		 "why": "While tacking you keep clear (rule 13), and having just become the boat ahead you owe the other boat room to keep clear (rule 15). If it had to swerve at once, you tacked too close. A rule can be broken without contact."}]},
	{"id": "rule18", "group": "The rules", "title": "At the marks: room for the inside boat",
	 "text": "Rule 18. Round every mark there is an imaginary circle three boat lengths out, called the zone. What matters is the picture at the moment the first boat reaches it. If the boats overlap then, the outside boat must give the inside boat room to round the mark. If they do not overlap, the boat behind must give the boat ahead room.\n\nThat is 'mark-room', and it outranks the other rules while the boats round. Two places it does not apply: at a start-line mark as you come up to start, and between boats on opposite tacks at a windward mark - there, plain port-and-starboard (rule 10) decides.",
	 "scene": {"wind": 0, "time": 7.0, "marks": [{"x": 60, "y": 40, "zone": 24}], "notes": [{"x": 80, "y": 16, "text": "the zone"}],
		"boats": [{"name": "A", "col": A, "path": [[54, 4, 180], [54, 30, 180], [56, 45, 125], [64, 47, 65], [73, 39, 45]]}, {"name": "B", "col": B, "path": [[46, 4, 180], [46, 32, 180], [49, 50, 130], [62, 55, 70], [75, 46, 45]]}]},
	 "quiz": [
		{"q": "A and B reach the zone overlapped, A nearer the mark. What does B owe A?", "options": ["Nothing: B is the leeward boat", "Room to round the mark", "B must let A pass completely before rounding"], "answer": 1,
		 "scene": {"wind": 0, "time": 4.0, "marks": [{"x": 60, "y": 40, "zone": 24}], "boats": [{"name": "A", "col": A, "path": [[54, 6, 180], [54, 22, 180]]}, {"name": "B", "col": B, "path": [[46, 6, 180], [46, 22, 180]]}]},
		 "why": "A is inside and overlapped at the zone, so B gives A room to sail to the mark and round it - no more than that."},
		{"q": "You catch up and poke your bow inside another boat when it is already two lengths from the mark. Are you entitled to room?", "options": ["Yes: I am the inside boat now", "No: we were not overlapped when it reached the zone"], "answer": 1,
		 "why": "The zone is three lengths. The other boat was clear ahead when it got there, so you must give it room; an overlap made inside the zone comes too late."}]},
	{"id": "penalties", "group": "The rules", "title": "Contact, marks and penalties",
	 "text": "Rule 14: avoid contact if you reasonably can, even when you have right of way. If the other boat is not keeping clear, steer away and protest; do not prove your point with a collision. Rule 31: you may not touch a mark.\n\nWhen you break a right-of-way rule, you clear yourself with a Two-Turns Penalty: get well away from other boats, then turn two full circles in the same direction, each with a tack and a gybe. Touching a mark costs one turn. In the game a message tells you which rule you broke and why. Press V to accept the penalty if it has not started by itself, then sail the circles: the game counts them. If another boat fouls you and sails on, press Y to protest.",
	 "scene": {"wind": 0, "time": 7.0, "boats": [{"name": "", "col": A, "path": [[66, 50, 315], [54, 38, 315], [50, 32, 45], [54, 28, 135], [57, 33, 225], [52, 36, 315], [38, 22, 315]]}]},
	 "quiz": [
		{"q": "You are on starboard. A port-tack boat is not keeping clear and will hit you unless you bear away. What should you do?", "options": ["Hold my course: I have right of way", "Bear away to avoid the collision, then protest"], "answer": 1,
		 "why": "Right of way never excuses a collision you could have avoided. Avoid it, then protest (Y in the game) - the other boat still broke rule 10."},
		{"q": "You brush the windward mark with your boom while rounding. What now?", "options": ["Nothing, if no other boat was affected", "One penalty turn, clear of other boats", "Two penalty turns"], "answer": 1,
		 "why": "Touching a mark is a One-Turn Penalty: one circle with a tack and a gybe. Two turns are for breaking a right-of-way rule."}]},

	{"id": "shifts", "group": "Tactics", "title": "Lifts and headers",
	 "text": "The wind never stays still: it swings a few degrees one way, then back. Because you sail at a fixed angle to the wind, every swing turns your boat too. A shift that lets you point closer to the mark is a lift. One that pushes your bow away from the mark is a header - and a header for you is a lift for a boat on the other tack.\n\nSo the first rule of upwind tactics: tack on the headers. Stay on a tack while it is lifted; when you get headed, the other tack has become the good one. Watch the HEADING box: on starboard tack the number going up is a lift; on port tack, going down is a lift.",
	 "scene": {"wind": [0, 20], "time": 7.0, "marks": [{"x": 50, "y": 5}], "notes": [{"x": 22, "y": 14, "text": "A is lifted"}, {"x": 82, "y": 34, "text": "B is headed"}],
		"boats": [{"name": "A", "col": A, "path": [[72, 54, 315], [56, 38, 315], [48, 23, 335], [42, 9, 335]]}, {"name": "B", "col": B, "path": [[28, 54, 45], [44, 38, 45], [58, 31, 65], [72, 24, 65]]}]},
	 "quiz": [
		{"q": "You are beating on starboard tack and the wind swings to the right (clockwise). What has happened to you?", "options": ["I have been lifted: I can point closer to the mark", "I have been headed: I should tack"], "answer": 0,
		 "why": "On starboard tack a swing to the right lets you turn right, towards the mark: a lift. Stay on it. The same swing heads the boats on port."},
		{"q": "You are on port tack and get headed by 10 degrees. What is usually the right move?", "options": ["Hold on and hope it comes back", "Tack: the header on port is a lift on starboard"], "answer": 1,
		 "why": "When the wind swings back and forth, tacking on each header keeps you on the lifted tack nearly all the time, and you sail a much shorter distance."}],
	 "drill": "headers", "drill_note": "Now try it: the wind swings 10 degrees each way every minute or two. The coach line tells you when you are lifted or headed, and the results show how much of the beat you spent on the lifted tack."},
	{"id": "persistent", "group": "Tactics", "title": "When the wind keeps turning one way",
	 "text": "Sometimes the wind does not swing back: a sea breeze filling in, or weather moving through, turns it steadily one way all leg. Now 'tack on the headers' is wrong. If the wind is going to keep turning right, you want to be on the right-hand side when it does - so you sail towards the new wind first, even though that tack looks headed, and then tack and ride a lift that keeps getting better all the way to the mark.\n\nIn the picture the wind turns right. B goes right first and comes in fast; A took the early lift out to the left and ends up sailing a long way round. Sea breezes in the northern hemisphere nearly always turn right as the afternoon goes on.",
	 "scene": {"wind": [0, 25], "time": 8.0, "marks": [{"x": 52, "y": 6}],
		"boats": [{"name": "A", "col": A, "path": [[46, 55, 315], [30, 40, 322], [20, 24, 338], [22, 19, 70], [40, 12, 70]]}, {"name": "B", "col": B, "path": [[50, 55, 45], [64, 42, 55], [74, 36, 70], [72, 31, 340], [55, 9, 340]]}]},
	 "quiz": [
		{"q": "You expect the wind to turn steadily to the left for the whole beat. Which way do you go first?", "options": ["Left, towards where the wind is going", "Right, away from it", "Straight up the middle, tacking on every header"], "answer": 0,
		 "why": "Sail towards the new wind first. Out on the left you will be lifted more and more on the tack back to the mark."}],
	 "drill": "persistent", "drill_note": "Now try it: the wind keeps turning one way all beat (you are not told which - watch the first minute). The Drills menu also has the sea breeze, the slow swing and a front to practise on."},
	{"id": "downwind", "group": "Tactics", "title": "Downwind: gybe on the lifts",
	 "text": "Downwind the shifts still matter, but the rule turns over. Upwind you want to be on the tack that points you closest to the mark, and that is the lifted one. Downwind the gybe that points you closest to the mark is the headed one. So upwind you tack on the headers, and downwind you gybe on the lifts.\n\nYou do not have to work that out while racing. Ask one question on every leg: which tack or gybe points my bow closer to the next mark right now? Sail that one. In the drills the coach line answers it for you until you can see it yourself.",
	 "scene": {"wind": 0, "time": 7.0, "marks": [{"x": 50, "y": 55}],
		"boats": [{"name": "", "col": A, "path": [[50, 5, 150], [60, 22, 150], [61, 25, 210], [46, 50, 210]]}]},
	 "quiz": [
		{"q": "You are running downwind and a shift leaves your bow pointing well away from the leeward mark. What do you do?", "options": ["Gybe: the other gybe now points closer to the mark", "Hold on: downwind the shifts do not matter"], "answer": 0,
		 "why": "Same question as upwind - which one points closer to the mark? If it is the other gybe, gybe."}],
	 "drill": "gybe", "drill_note": "Now try it: one lap with a swinging wind. The results show how much of the run you spent on the favoured gybe."},
	{"id": "laylines", "group": "Tactics", "title": "Laylines and the middle of the course",
	 "text": "A layline is the line along which you can reach the mark on one tack without tacking again. There are two, running down from the windward mark like an upside-down V. Once you are on one, you have no choices left: a header means you can no longer make the mark, and a lift means you have sailed further than you needed.\n\nSo good sailors keep away from the laylines until late, and stay nearer the middle, where every shift can still be used. Sailing past the layline ('overstanding') is pure extra distance. In the game press L to draw the laylines on the chart, and tack for the mark when you reach one.",
	 "scene": {"wind": 0, "time": 8.0, "marks": [{"x": 50, "y": 6}], "lines": [{"a": [50, 6], "b": [96, 52], "dash": true}, {"a": [50, 6], "b": [4, 52], "dash": true}], "notes": [{"x": 84, "y": 30, "text": "layline"}, {"x": 16, "y": 30, "text": "layline"}],
		"boats": [{"name": "", "col": A, "path": [[56, 56, 315], [44, 44, 315], [45, 41, 45], [59, 27, 45], [60, 24, 315], [49, 13, 315], [50, 10, 45]]}]},
	 "quiz": [
		{"q": "Early in the beat, where do you usually want to be?", "options": ["Out at a layline as soon as possible, so only one tack is left", "Nearer the middle, keeping both tacks open"], "answer": 1,
		 "why": "From the middle you can use shifts either way. On a layline the next header leaves you short of the mark and the next lift is wasted."}]},
	{"id": "clearair", "group": "Tactics", "title": "Clear air, and covering",
	 "text": "A sail leaves a zone of slow, disturbed wind behind and to leeward of it, a few boat lengths long. Sit in another boat's 'dirty air' and you go slower and point lower than it does. If you find yourself there after the start or a mark, do something soon: tack away for a clear lane, or bear off a little to get your wind free.\n\nThe same thing works for you. When you are ahead near the end of a race, stay between the boat behind and the next mark, so any shift that helps it helps you too. That is covering. Whichever way it goes, you go.",
	 "scene": {"wind": 0, "time": 7.0, "notes": [{"x": 70, "y": 40, "text": "dirty air"}],
		"boats": [{"name": "A", "col": A, "path": [[58, 40, 315], [32, 14, 315]]}, {"name": "B", "col": B, "path": [[66, 56, 315], [56, 46, 315], [56, 42, 45], [72, 26, 45]]}]},
	 "quiz": [
		{"q": "Just after the start a boat is close ahead and to windward of you, and you are slow. What is the usual cure?", "options": ["Sheet in harder and wait", "Tack away, or foot off, to find clear wind"], "answer": 1,
		 "why": "You are in its dirty air and will keep losing. A tack costs a few lengths once; staying costs them all the way up the beat."},
		{"q": "You lead by a few lengths on the last beat. The boat behind tacks. What does a covering leader do?", "options": ["Tack too, staying between it and the finish", "Carry on to the layline"], "answer": 0,
		 "why": "Stay between your rival and the mark. Splitting sides gives it a chance to gain on a shift you are not in."}]},
]
