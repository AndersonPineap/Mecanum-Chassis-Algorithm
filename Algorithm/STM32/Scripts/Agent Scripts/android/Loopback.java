import com.example.kumoriremote.*;
import static com.example.kumoriremote.WireKt.*;
import java.io.*;
import java.util.*;
import kotlin.Unit;

// Pilot owns the session, counters, timestamps, framing and ACK handling.
// Only clocks, foreground callbacks and transport are simulated.
final class Loopback implements AutoCloseable {
    static final HexFormat HEX = HexFormat.of();
    static final byte[] KEY = HEX.parseHex("000102030405060708090a0b0c0d0e0f");
    record Reply(long due, int op, byte[] bytes) {}
    final Queue<Reply> replies = new ArrayDeque<>();
    final Process car;
    final PrintWriter input;
    final BufferedReader output;
    final Pilot pilot;
    final Wire wire = new Wire(KEY);
    final int rtt;
    final boolean bt;
    long now, lastSend;
    int frames, skipped, rejected = -1;
    byte[] sent;

    Loopback(String model, int port, int rtt) throws IOException {
        this.rtt = rtt;
        bt = port == 2;
        pilot = new Pilot(port, KEY, new Profile().validate(), frame -> {
            check(sent == null, "multiple sends");
            sent = frame;
            return Unit.INSTANCE;
        });
        // This harness issues BEGIN and UNLOCK itself.
        pilot.setAuto(false);
        car = new ProcessBuilder(model, "loopback").redirectError(ProcessBuilder.Redirect.INHERIT).start();
        input = new PrintWriter(car.getOutputStream(), true);
        output = car.inputReader();
    }
    public void close() {
        input.close();
        car.destroy();
    }
    static void check(boolean ok, String what) {
        if (!ok) throw new AssertionError(what);
    }
    void transmit() throws IOException {
        check(sent != null && rejected < 0, "missing send or prior rejection at " + now);
        int op = u(wire.read(sent), 1);
        // At fixed one-way delay, consecutive frames arrive at the same spacing as sent.
        input.println((now - lastSend) + " " + pilot.getSource() + " " + HEX.formatHex(sent));
        sent = null;
        lastSend = now;
        ++frames;
        String response = output.readLine();
        check(response != null, "MCU model exited");
        if (response.equals("-")) { rejected = op; System.out.printf("drop op=%d at %d, port=%d RTT=%d%n", op, now, pilot.getSource(),rtt); }
        else replies.add(new Reply(now + rtt, op, HEX.parseHex(response)));
    }
    Status ack(int op) throws IOException {
        Reply reply = replies.poll();
        check(reply != null && reply.op == op, "expected ACK for " + op + " at " + now);
        // The 80 ms periodic attempt must never reuse the previous BT ACK.
        if (bt && now < lastSend + 80 && lastSend + 80 < reply.due) {
            now = lastSend + 80;
            pilot.pulse(now);
            check(sent == null && !pilot.getFailed(), "extra periodic BT request");
            ++skipped;
        }
        now = reply.due;
        pilot.receive(reply.bytes, now);
        Status s = pilot.getStatus();
        check(!pilot.getFailed() && s != null && s.getResult() == 0 && s.getFault() == 0 &&
              s.getMode() == 1 && Arrays.equals(s.getB(), wire.read(reply.bytes)),
              "Kotlin rejected ACK for op " + op + " at " + now + " ms " + pilot.getError());
        if (bt && op != RELEASE) {
            // MainActivity invokes pump(time) on the foreground thread immediately after receive.
            pilot.pulse(now);
            if (sent != null) transmit();
        } else if (!bt) now += 32 - rtt;
        return s;
    }
    Status exchange(int op) throws IOException {
        boolean periodic = switch (op) {
            case HELLO, POLL, CONFIG, INPUT, TRIAL -> true;
            default -> false;
        };
        if (!bt || op == HELLO) {
            if (periodic) pilot.pulse(now);
            else pilot.command(op, now);
            transmit();
        } else if (!periodic) {
            // A periodic packet is already in flight when the operator taps the button.
            int previous = replies.element().op;
            now += Math.min(55, 219-rtt);
            pilot.command(op, now);
            if (op == UNLOCK) {
                check(previous == POLL && sent == null && pilot.getPending() == UNLOCK,
                      "UNLOCK did not wait for the in-flight POLL");
            } else transmit();
            ack(previous);
        }
        return ack(op);
    }
    void connect() throws IOException {
        check(!exchange(HELLO).getMine(), "unexpected owner on HELLO");
        check(exchange(POLL).getMine(), "POLL ownership");
        exchange(CONFIG);
        check(pilot.getReady() && pilot.getMatched(), "CONFIG CRC/version");
    }
    void start() throws IOException {
        check(exchange(BEGIN).getRemaining() == 600, "race clock");
        check(exchange(UNLOCK).getArmed() && pilot.getDriving(), "UNLOCK");
    }
    void run() throws IOException {
        connect();
        Controls controls = pilot.getInput();
        controls.setTrial(3);
        controls.setValue(90);
        if (bt) exchange(POLL);
        check(exchange(TRIAL).getTesting(), "claw trial");
        check(exchange(STOP).getGrip() == 90, "claw hold");
        for (int i = 0; !pilot.getReady() && i < 4; ++i) exchange(POLL);
        start();
        controls.setF(20);
        controls.setR(-10);
        controls.setYaw(10);
        controls.setLift(25);
        controls.setSpin(-30);
        controls.setGrip(45);
        if (bt) exchange(INPUT); // first, all-centered INPUT emitted on UNLOCK ACK
        int grip = exchange(INPUT).getGrip();
        check(grip == 90 || grip == 45, "unexpected grip during TIM8 preload");
        check(exchange(INPUT).getGrip() == 45, "manual target not applied after timer update");
        controls.play(pilot.getProfile().getCombos().get(0));
        if (bt) exchange(INPUT); // prior manual packet
        boolean first = false, second = false;
        for (int i = 0; controls.getCombo() != null && i < 50; ++i) {
            Status s = exchange(INPUT);
            check(s.getAction() == controls.getId(), "action id");
            if (s.getFinished() && s.getIndex() == 0) first = true;
            if (s.getFinished() && s.getIndex() == 1) second = true;
        }
        check(first && second && controls.getCombo() == null, "step acknowledgements");
        check(exchange(INPUT).getAction() == 0, "manual takeover");
        controls.reset();
        for (int i = 0; i < 500; ++i) {
            Status s = exchange(INPUT);
            check(s.getArmed() && s.getMine(), "lost lease");
        }
        if (!bt || rtt==110) runRoute();
        Status stopped = exchange(STOP);
        check(!stopped.getArmed() && stopped.getRemaining() > 0, "STOP");
        for (int i = 0; !pilot.getReady() && i < 4; ++i) exchange(POLL);
        check(exchange(END).getRemaining() == 0, "END");
        check(exchange(RELEASE).getOwner() == 0, "RELEASE");
        check(rejected < 0 && replies.isEmpty() && (!bt || skipped >= 500), "incomplete run");
        System.out.printf("PASS port=%d frames=%d simulated RTT=%d ms skipped timer attempts=%d%n",
                          pilot.getSource(), frames, rtt, skipped);
    }
    void probeExpiry(int spacing) throws IOException {
        connect();
        start();
        pilot.getInput().setF(20);
        for(int i=1;i<spacing;++i) exchange(INPUT);
        Reply lost=replies.poll();
        check(lost != null && lost.op == INPUT, "expected a motion reply to drop");
        now += 710;
        pilot.pulse(now);
        check(!pilot.getDriving() && !pilot.getFailed(), "missing reply did not pause drive");
        check(sent != null && u(wire.read(sent),1)==STOP, "did not request STOP");
        transmit();
        check(rejected==STOP, "expired STOP unexpectedly accepted");
        rejected=-1;
        now += 220;
        pilot.pulse(now);
        check(sent != null && u(wire.read(sent),1)==HELLO, "no resync with expired tick");
        transmit();
        Status s=ack(HELLO);
        check(s.getMine() && !s.getArmed() && s.getRemaining()>0 && !pilot.getDriving(),
              "lease did not pause, or owner/permission was lost");
        check(replies.isEmpty() || replies.element().op==POLL, "drive resumed without unlock");
        System.out.printf("PASS BT RTT=%d ms, dropped INPUT ACK, retained owner with outputs stopped%n", rtt);
    }
    void stopWithStaleTick() throws IOException {
        connect();
        start();
        now += 55;
        pilot.stop(now);
        transmit();
        check(rejected==STOP, "expected a STOP with an expired tick");
        rejected=-1;
        ack(INPUT);
        Status s=ack(STOP);
        check(!s.getArmed() && s.getMine() && !pilot.getDriving(), "fresh STOP did not take effect");
        System.out.println("PASS stale STOP retried after a fresh reply at 200 ms RTT");
    }
    void rejectLateReply() throws IOException {
        pilot.pulse(now);
        transmit();
        Reply r=replies.remove();
        pilot.receive(r.bytes,r.due);
        check(pilot.getStatus()==null && !pilot.getDriving(), "reply exceeded freshness limit");
        System.out.printf("PASS RTT=%d ms, late response rejected%n",rtt);
    }
    void cancelPreflight() throws IOException {
        connect();
        exchange(BEGIN);
        now += 55;
        pilot.command(UNLOCK, now);
        check(sent == null && pilot.getPending() == UNLOCK, "expected deferred UNLOCK");
        pilot.stop(now);
        transmit();
        ack(POLL);
        check(!ack(STOP).getArmed() && !ack(POLL).getArmed() && !pilot.getDriving(),
              "STOP failed to cancel the pending UNLOCK");
        System.out.println("PASS BT STOP cancels pending UNLOCK");
    }
    void runRoute() throws IOException {
        Controls controls=pilot.getInput();
        controls.setRoute(new AutoRun(211,new AutoConfig(),100));
        if (bt) exchange(INPUT);
        boolean forward=false, right=false;
        for (int i=0; i<3000; ++i) {
            Status s=exchange(INPUT);
            check(s.getRouteId()==211 && !s.getSpin(), "route id or spin");
            if(s.getRoutePhase()==RoutePhase.Forward && s.getRouteMm()>500) forward=true;
            if(s.getRoutePhase()==RoutePhase.Right && s.getRouteMm()>350) right=true;
            if(s.getRoutePhase()==RoutePhase.Done) {
                check(forward && right && s.getStill() && Math.abs(s.getRouteMm()-700)<=6, "route finish");
                controls.reset();
                if(bt) exchange(INPUT);
                check(exchange(INPUT).getRouteId()==0, "route release");
                System.out.println("PASS route forward/right, port="+pilot.getSource());
                return;
            }
            check(s.getRoutePhase()!=RoutePhase.Aborted, "route aborted");
        }
        throw new AssertionError("route timeout");
    }
    public static void main(String[] args) throws IOException {
        try (var wifi = new Loopback(args[0], 1, 10)) { wifi.run(); }
        for (int rtt : new int[]{100, 110, 120, 129, 130, 140, 200})
            try (var bt = new Loopback(args[0], 2, rtt)) { bt.run(); }
        try (var bt = new Loopback(args[0], 2, 100)) { bt.probeExpiry(20); }
        try (var bt = new Loopback(args[0], 2, 200)) { bt.probeExpiry(10); }
        try (var bt = new Loopback(args[0], 2, 200)) { bt.stopWithStaleTick(); }
        for(int rtt : new int[]{300,400})
            try(var bt=new Loopback(args[0],2,rtt)) { bt.rejectLateReply(); }
        try (var bt = new Loopback(args[0], 2, 100)) { bt.cancelPreflight(); }
    }
}
